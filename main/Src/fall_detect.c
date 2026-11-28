/*
*********************************************************************************************************
*	文 件 名: fall_detect.c
*	功能说明: 跌倒检测 + 跌倒报警（三段式：自由落体 → 落地冲击 → 冲击后静止）
*	硬件依据: MPU6050 加速度量程 ±2g（16384 LSB/g，见 mpu6050.c 的 ACCEL_CONFIG=0x01）
*	采样节奏: 50Hz（20ms 一次）。冲击只持续几十毫秒，太慢会漏掉。
*	报警: 蜂鸣器循环“滴滴滴”，手表弹窗由 GUI 轮询 Fall_TakeAlert() 弹出；
*	      手机网页 /fall 接口可开关该功能，状态存 NVS。
*********************************************************************************************************
*/
#include "Inc/fall_detect.h"
#include "Inc/mpu6050.h"       /* 加速度读取 */
#include "Inc/buzzer.h"        /* Buzzer_On / Buzzer_Off */
#include "Inc/music.h"         /* 放音乐时先停，避免抢 PWM */
#include "Inc/iot_cloud.h"     /* 联调：跌倒事件上报 yihu/watch/{dev}/event */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include <math.h>              /* sqrtf / fabsf */
#include <stdio.h>             /* snprintf */
#include <string.h>            /* memcpy / strlen */

static const char *TAG = "fall";

#define FALL_SAMPLE_MS        20        /* 采样周期：50Hz */
#define FALL_G_RAW            16384.0f  /* ±2g 量程下 1g 对应的原始值 */

/* 三段判据（单位 g，1g = 静止时的重力加速度） */
#define FALL_FREEFALL_G       0.60f     /* 自由落体：模长低于此值 */
#define FALL_FREEFALL_MIN_MS  60        /* 下落至少持续这么久才算（防单点毛刺） */
#define FALL_FREEFALL_MAX_MS  900       /* 下落阶段最长这么久，超时视为普通晃动 */
#define FALL_IMPACT_G         1.70f     /* 落地冲击：模长超过此值（±2g 接近满量程） */
#define FALL_STILL_G          0.30f     /* 冲击后“躺着不动”：||a|-1g| 小于此值 */
#define FALL_STILL_MS         900       /* 静止持续这么久才确认跌倒 */
#define FALL_CONFIRM_MAX_MS   3000      /* 冲击后观察窗口，超过就放弃本次 */

#define FALL_ALARM_MAX_MS     60000     /* 报警最多持续 60 秒（无人确认时自动停） */
#define FALL_COOLDOWN_MS      10000     /* 报警结束后的冷却，避免连续重触发 */
#define FALL_ALARM_TEXT       "检测到跌倒"

/* ---------------- 开关（NVS） ---------------- */
static volatile bool s_enabled = true;       /* 默认开：跌倒报警属于安全功能 */

static void fall_load_enabled(void)
{
    nvs_handle_t h;
    if (nvs_open("fall", NVS_READONLY, &h) == ESP_OK) {
        uint8_t v = 1;
        if (nvs_get_u8(h, "en", &v) == ESP_OK)
            s_enabled = (v != 0);
        nvs_close(h);
    }
}

bool Fall_GetEnabled(void)
{
    return s_enabled;
}

void Fall_SetEnabled(bool on)
{
    bool changed = (s_enabled != on);
    s_enabled = on;
    if (changed) {
        nvs_handle_t h;
        if (nvs_open("fall", NVS_READWRITE, &h) == ESP_OK) {
            nvs_set_u8(h, "en", on ? 1 : 0);
            nvs_commit(h);
            nvs_close(h);
        }
        ESP_LOGI(TAG, "跌倒报警已%s（已存 NVS）", on ? "打开" : "关闭");
    }
    if (!on)
        Fall_Ack();                          /* 关开关顺手把正在响的报警停掉 */
}

/* ---------------- 报警状态 ---------------- */
static volatile bool s_alarm_active = false;  /* 正在报警（蜂鸣循环进行中） */
static volatile bool s_beep_running = false;  /* 蜂鸣任务是否在跑 */
static volatile bool s_alert_ready  = false;  /* 有未取走的弹窗事件 */
static char s_alert_text[24];
static uint32_t s_cooldown_until = 0;         /* 冷却结束时刻（tick） */

static void fall_beep_task(void *arg)
{
    (void)arg;
    uint32_t start = xTaskGetTickCount();
    s_beep_running = true;

    while (s_alarm_active) {
        for (int i = 0; i < 3 && s_alarm_active; i++) {
            Buzzer_On();
            vTaskDelay(pdMS_TO_TICKS(150));
            Buzzer_Off();
            vTaskDelay(pdMS_TO_TICKS(120));
        }
        /* 报警太久没人管就自动停：避免一直响到没电 */
        if ((int32_t)(xTaskGetTickCount() - start) > (int32_t)pdMS_TO_TICKS(FALL_ALARM_MAX_MS)) {
            ESP_LOGW(TAG, "跌倒报警 60 秒无人确认，自动停止");
            s_alarm_active = false;
        }
        vTaskDelay(pdMS_TO_TICKS(900));
    }

    Buzzer_Off();
    s_beep_running = false;
    vTaskDelete(NULL);
}

bool Fall_IsAlarming(void)
{
    return s_alarm_active;
}

void Fall_Ack(void)
{
    if (s_alarm_active) {
        s_alarm_active = false;
        Buzzer_Off();
        ESP_LOGI(TAG, "跌倒报警已被用户确认");
    }
    s_alert_ready = false;   /* 连带把还没弹出来的弹窗事件一起撤掉 */
}

bool Fall_TakeAlert(char *buf, size_t len)
{
    if (!s_alert_ready)
        return false;
    s_alert_ready = false;
    if (buf != NULL && len > 0) {
        size_t n = strlen(s_alert_text);
        if (n >= len) n = len - 1;
        memcpy(buf, s_alert_text, n);
        buf[n] = '\0';
    }
    return true;
}

/* 确认跌倒：弹窗 + 蜂鸣循环 + 上报后端 */
static void fall_trigger(float freefall_g, float impact_g, uint32_t still_ms)
{
    s_alarm_active = true;
    s_alert_ready = true;
    snprintf(s_alert_text, sizeof(s_alert_text), "%s", FALL_ALARM_TEXT);
    s_cooldown_until = xTaskGetTickCount() + pdMS_TO_TICKS(FALL_COOLDOWN_MS);

    ESP_LOGW(TAG, "检测到跌倒，启动报警（蜂鸣 + 弹窗）");

    /* 联调：把三段式判据的实测值一起发给后端（仅 IOT_USE_EMQX_BROKER=1 时真正发出） */
    IOT_PublishFallEvent(freefall_g, impact_g, still_ms);

    /* 音乐任务每 20ms 会关一次 PWM，先停掉，否则报警声被掐断 */
    if (Music_IsPlaying()) {
        Music_Stop();
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    if (!s_beep_running) {
        if (xTaskCreate(fall_beep_task, "fall_beep", 2048, NULL, 4, NULL) != pdPASS)
            ESP_LOGE(TAG, "跌到报警任务创建失败");
    }
}

/* ---------------- 检测任务 ---------------- */
typedef enum {
    FALL_IDLE = 0,   /* 平时：等自由落体 */
    FALL_FREEFALL,   /* 已进入自由落体，等冲击 */
    FALL_CONFIRM,    /* 已有冲击，等“躺着不动”确认 */
} fall_state_t;

static void fall_task(void *arg)
{
    (void)arg;
    fall_state_t st = FALL_IDLE;
    uint32_t ff_tick = 0;      /* 自由落体开始时刻 */
    uint32_t imp_tick = 0;     /* 冲击时刻 */
    uint32_t still_ms = 0;     /* 冲击后累计静止时长 */
    float ff_mag = 0.0f;       /* 自由落体时的最小模长（上报用） */
    float imp_mag = 0.0f;      /* 冲击时的最大模长（上报用） */

    ESP_LOGI(TAG, "跌倒检测任务启动（50Hz，自由落体 %.2fg / 冲击 %.2fg）",
             (double)FALL_FREEFALL_G, (double)FALL_IMPACT_G);

    while (1) {
        if (!s_enabled || !MPU6050_IsReady()) {
            st = FALL_IDLE;
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        int16_t ax = 0, ay = 0, az = 0;
        MPU6050_ReadAccel(&ax, &ay, &az);

        /* 全 0：I2C 读失败或器件未就绪，不能当成“失重”，直接跳过本帧 */
        if (ax == 0 && ay == 0 && az == 0) {
            vTaskDelay(pdMS_TO_TICKS(FALL_SAMPLE_MS));
            continue;
        }

        float mag = sqrtf((float)ax * (float)ax +
                          (float)ay * (float)ay +
                          (float)az * (float)az) / FALL_G_RAW;
        uint32_t now = xTaskGetTickCount();

        /* 冷却期：刚报过警，先把状态压回 IDLE，免得起身那一下又触发 */
        if ((int32_t)(now - s_cooldown_until) < 0 && st != FALL_CONFIRM) {
            st = FALL_IDLE;
            vTaskDelay(pdMS_TO_TICKS(FALL_SAMPLE_MS));
            continue;
        }

        switch (st) {
        case FALL_IDLE:
            if (mag < FALL_FREEFALL_G) {
                st = FALL_FREEFALL;
                ff_tick = now;
                ff_mag = mag;
                ESP_LOGD(TAG, "自由落体开始 mag=%.2fg", (double)mag);
            }
            break;

        case FALL_FREEFALL:
            if ((int32_t)(now - ff_tick) > (int32_t)pdMS_TO_TICKS(FALL_FREEFALL_MAX_MS)) {
                st = FALL_IDLE;               /* 下落太久：只是被慢速拿起/放下 */
            } else if (mag > FALL_IMPACT_G) {
                /* 下落够时长 + 出现冲击 = 撞地/撞桌，进入静止确认 */
                if ((int32_t)(now - ff_tick) >= (int32_t)pdMS_TO_TICKS(FALL_FREEFALL_MIN_MS)) {
                    st = FALL_CONFIRM;
                    imp_tick = now;
                    imp_mag = mag;
                    still_ms = 0;
                    ESP_LOGD(TAG, "检测到冲击 mag=%.2fg", (double)mag);
                } else {
                    st = FALL_IDLE;
                }
            }
            break;

        case FALL_CONFIRM:
            if ((int32_t)(now - imp_tick) > (int32_t)pdMS_TO_TICKS(FALL_CONFIRM_MAX_MS)) {
                st = FALL_IDLE;               /* 冲击后还在动：多半是跑跳/磕碰 */
            } else if (fabsf(mag - 1.0f) < FALL_STILL_G) {
                still_ms += FALL_SAMPLE_MS;
                if (still_ms >= FALL_STILL_MS) {
                    st = FALL_IDLE;
                    fall_trigger(ff_mag, imp_mag, still_ms);
                }
            } else if (mag > FALL_IMPACT_G) {
                still_ms = 0;                 /* 二次冲击：静止计时重来 */
                if (mag > imp_mag)
                    imp_mag = mag;
            } else {
                still_ms = 0;                 /* 有明显动作：不判跌倒 */
            }
            break;

        default:
            st = FALL_IDLE;
            break;
        }

        vTaskDelay(pdMS_TO_TICKS(FALL_SAMPLE_MS));
    }
}

void Fall_Init(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    fall_load_enabled();
    ESP_LOGI(TAG, "跌倒报警%s（默认开，网页可改）", s_enabled ? "已启用" : "已关闭");

    /* 任务自己等 MPU6050_IsReady()，所以放在 MPU6050_Init 之前启动也不会读错数据 */
    xTaskCreatePinnedToCore(fall_task, "fall", 3072, NULL, 3, NULL, 1);
}
