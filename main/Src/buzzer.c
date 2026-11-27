/*
*********************************************************************************************************
*	文 件 名: buzzer.c
*	功能说明: 蜂鸣器驱动 + 健康阈值报警（阈值可调，NVS 持久化）
*	硬件连接: 蜂鸣器正极 -> GPIO15，使用 PWM 驱动以增大音量
*	报警逻辑: 仅测量完成后调用 Buzzer_CheckAlert()，以最终结果报警，不刷屏
*********************************************************************************************************
*/
#include "Inc/buzzer.h"         /* g_thresholds、蜂鸣 API */
#include "Inc/music.h"          /* 音乐播放时暂停阈值报警，避免抢 PWM */
#include "Inc/health.h"         /* Buzzer_CheckAlert 读 g_health */
#include "driver/ledc.h"        /* PWM 驱动蜂鸣器 */
#include "driver/gpio.h"        /* Buzzer_Init 里强制把 GPIO15 配成推挽输出 */
#include "esp_err.h"            /* esp_err_to_name */
#include "freertos/FreeRTOS.h"  /* 须先于 task.h（IDF/FreeRTOS 要求） */
#include "freertos/task.h"      /* vTaskDelay、pdMS_TO_TICKS */
#include "nvs_flash.h"          /* nvs_flash_init、erase */
#include "nvs.h"                /* nvs_open、get/set_blob、commit、close */
#include "esp_log.h"            /* ESP_LOGI/LOGE 标签日志 */
#include <string.h>             /* memcmp / strcmp */
#include <time.h>               /* 保留读数的时间戳判断，避免旧数据反复报警 */
#include <stdio.h>              /* snprintf：报警文案 */

#define BUZZER_LEDC_TIMER   LEDC_TIMER_0       /* 使用 LEDC 定时器 0 产生 PWM 载波 */
#define BUZZER_LEDC_CHANNEL LEDC_CHANNEL_0     /* 使用通道 0 输出到 GPIO */
#define BUZZER_LEDC_MODE    LEDC_LOW_SPEED_MODE /* 低速模式，足够音频段 PWM */
#define BUZZER_FREQ_HZ      2500               /* 蜂鸣器典型驱动频率 Hz */
/* 10 位分辨率：低音 262Hz 也能分频出来；8 位时定时器最低频率约 305Hz，
 * 《起风了》开头的低音 1/2/3 会发不准甚至 set_freq 失败。 */
#define BUZZER_RESOLUTION   LEDC_TIMER_10_BIT  /* 占空比分辨率 10 位 */
#define BUZZER_DUTY_MAX     (1 << 10)          /* 满量程计数值 1024 */
#define BUZZER_DUTY_HALF    512                /* 50% 占空比，音量较大 */

/* 同一类报警的去抖窗口：60 秒内只响一次，避免连续测量时“滴滴滴”停不下来 */
#define ALERT_DEDUPE_MS     60000

static const char *TAG = "buzzer";             /* esp_log 打印用模块名 */

AlertThresholds g_thresholds;                  /* 全局报警阈值，设置页/UI 与 NVS 共用 */

static int clamp_int(int v, int min_v, int max_v)
{
    if (v < min_v) return min_v;
    if (v > max_v) return max_v;
    return v;
}

static float clamp_float(float v, float min_v, float max_v)
{
    if (v < min_v) return min_v;
    if (v > max_v) return max_v;
    return v;
}

/* 将阈值限制在合理区间，并保证上下限关系成立 */
static bool alert_sanitize_thresholds(void)
{
    AlertThresholds old = g_thresholds;

    g_thresholds.hr_high   = clamp_int(g_thresholds.hr_high, 90, 180);
    g_thresholds.hr_low    = clamp_int(g_thresholds.hr_low, 40, 80);
    g_thresholds.spo2_low  = clamp_int(g_thresholds.spo2_low, 88, 96);
    g_thresholds.sbp_high  = clamp_int(g_thresholds.sbp_high, 110, 180);
    g_thresholds.sbp_low   = clamp_int(g_thresholds.sbp_low, 70, 110);
    g_thresholds.dbp_high  = clamp_int(g_thresholds.dbp_high, 65, 110);
    g_thresholds.dbp_low   = clamp_int(g_thresholds.dbp_low, 40, 80);
    /* 体表温度上限：原来只允许 36.5~39.5，用户想把阈值设到 50（基本关掉温度报警）会被夹回去，
     * 表现为"改了没保存"。放宽到 30~60。 */
    g_thresholds.temp_high = clamp_float(g_thresholds.temp_high, 30.0f, 60.0f);
    g_thresholds.temp_low  = clamp_float(g_thresholds.temp_low, 33.0f, 34.0f);
    g_thresholds.bs_high   = clamp_float(g_thresholds.bs_high, 5.6f, 11.1f);
    g_thresholds.bs_low    = clamp_float(g_thresholds.bs_low, 3.0f, 5.5f);

    if (g_thresholds.hr_high <= g_thresholds.hr_low + 10)
        g_thresholds.hr_high = clamp_int(g_thresholds.hr_low + 10, 90, 180);
    if (g_thresholds.sbp_high <= g_thresholds.sbp_low + 10)
        g_thresholds.sbp_high = clamp_int(g_thresholds.sbp_low + 10, 110, 180);
    if (g_thresholds.dbp_high <= g_thresholds.dbp_low + 5)
        g_thresholds.dbp_high = clamp_int(g_thresholds.dbp_low + 5, 65, 110);
    if (g_thresholds.temp_high <= g_thresholds.temp_low + 0.3f)
        g_thresholds.temp_high = clamp_float(g_thresholds.temp_low + 0.3f, 30.0f, 60.0f);
    if (g_thresholds.bs_high <= g_thresholds.bs_low + 0.5f)
        g_thresholds.bs_high = clamp_float(g_thresholds.bs_low + 0.5f, 5.6f, 11.1f);

    return memcmp(&old, &g_thresholds, sizeof(g_thresholds)) != 0;
}

/** 将 g_thresholds 设为出厂默认 */
static void alert_load_defaults(void)
{
    g_thresholds.hr_high   = 120;   /* 默认心率上限 BPM */
    g_thresholds.hr_low    = 50;    /* 默认心率下限 BPM */
    g_thresholds.spo2_low  = 94;    /* 默认血氧下限 %（低于则报警） */
    g_thresholds.sbp_high  = 140;   /* 默认收缩压上限 mmHg */
    g_thresholds.sbp_low   = 90;    /* 默认收缩压下限 mmHg */
    g_thresholds.dbp_high  = 90;    /* 默认舒张压上限 mmHg */
    g_thresholds.dbp_low   = 60;    /* 默认舒张压下限 mmHg */
    g_thresholds.temp_high = 50.0f; /* 默认体表温度上限 °C：设到 50 等于基本不报温度异常（AHT20 测的是体表/环境温度） */
    g_thresholds.temp_low  = 34.0f; /* 默认体表温度下限 °C（原来 35.5 会误报“温度偏低”） */
    g_thresholds.bs_high   = 7.8f;  /* 默认血糖上限 mmol/L */
    g_thresholds.bs_low    = 3.9f;  /* 默认血糖下限 mmol/L */
}

/** NVS 初始化并从命名空间 alert 加载阈值 blob */
void Alert_Init(void)
{
    esp_err_t ret = nvs_flash_init(); /* 初始化 Flash 上的 NVS 子系统 */
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) { /* 分区满或格式升级 */
        nvs_flash_erase();            /* 擦除 NVS 分区后重试 */
        nvs_flash_init();             /* 再次初始化 */
    }

    alert_load_defaults();            /* 先填默认，若下面读 blob 成功则覆盖 */

    nvs_handle_t h;                   /* NVS 会话句柄 */
    bool changed = false;
    if (nvs_open("alert", NVS_READONLY, &h) == ESP_OK) { /* 只读打开命名空间 alert */
        size_t len = sizeof(g_thresholds); /* 传入缓冲最大长度，返回时可变 */
        if (nvs_get_blob(h, "thr", &g_thresholds, &len) == ESP_OK) { /* 读取键 thr 整块阈值 */
            ESP_LOGI(TAG, "Thresholds loaded from NVS"); /* 成功则从 Flash 恢复用户设置 */
        }
        nvs_close(h);                 /* 释放句柄 */
    }
    changed = alert_sanitize_thresholds();
    if (changed) {
        ESP_LOGW(TAG, "Thresholds sanitized to safe defaults/ranges");
        Alert_Save();
    }
}

/** 把 g_thresholds 写入 NVS */
void Alert_Save(void)
{
    alert_sanitize_thresholds();
    nvs_handle_t h;                   /* NVS 会话句柄 */
    if (nvs_open("alert", NVS_READWRITE, &h) == ESP_OK) { /* 读写打开以写入 blob */
        nvs_set_blob(h, "thr", &g_thresholds, sizeof(g_thresholds)); /* 写入整块结构体 */
        nvs_commit(h);                /* 提交事务落盘 */
        nvs_close(h);                 /* 关闭句柄 */
        ESP_LOGI(TAG, "Thresholds saved to NVS"); /* 打印保存成功 */
    }
}

/** LEDC 定时器+通道绑定 BUZZER_PIN */
void Buzzer_Init(void)
{
    /* 先把 GPIO15 从“可能是别的外设留下的状态”里恢复成普通输出：
     * 无源蜂鸣器靠 PWM 方波推动，引脚若是浮空/被复用成输入，占空比再对也不会响。 */
    gpio_reset_pin(BUZZER_PIN);
    gpio_set_direction(BUZZER_PIN, GPIO_MODE_OUTPUT);
    gpio_set_drive_capability(BUZZER_PIN, GPIO_DRIVE_CAP_3); /* 最大驱动能力，声音更响 */
    gpio_set_level(BUZZER_PIN, 0);                            /* 上电静音，避免“哒”一声 */

    ledc_timer_config_t timer_cfg = {
        .speed_mode      = BUZZER_LEDC_MODE,      /* 低速模式 */
        .duty_resolution = BUZZER_RESOLUTION,     /* 10 位分辨率 */
        .timer_num       = BUZZER_LEDC_TIMER,     /* 定时器编号 */
        .freq_hz         = BUZZER_FREQ_HZ,        /* PWM 频率 */
        .clk_cfg         = LEDC_AUTO_CLK,         /* 自动选时钟源 */
    };
    esp_err_t err = ledc_timer_config(&timer_cfg);    /* 应用定时器配置 */
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ledc_timer_config 失败: %s —— 蜂鸣器不会响", esp_err_to_name(err));
    }

    ledc_channel_config_t ch_cfg = {
        .gpio_num   = BUZZER_PIN,     /* 蜂鸣器所接 GPIO */
        .speed_mode = BUZZER_LEDC_MODE, /* 与定时器同速模式 */
        .channel    = BUZZER_LEDC_CHANNEL, /* 通道号 */
        .intr_type  = LEDC_INTR_DISABLE,
        .timer_sel  = BUZZER_LEDC_TIMER, /* 绑定到上面定时器 */
        .duty       = 0,             /* 初始占空比 0 静音 */
        .hpoint     = 0,             /* 相位起点 */
    };
    err = ledc_channel_config(&ch_cfg);   /* 应用通道配置，GPIO 输出 PWM */
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ledc_channel_config 失败: %s —— 蜂鸣器不会响", esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "蜂鸣器就绪：GPIO%d，%u Hz，10bit/50%% 占空比（无源蜂鸣器）",
             BUZZER_PIN, (unsigned)BUZZER_FREQ_HZ);
}

/** 50% 占空比 PWM 输出（报警用固定 2500Hz） */
void Buzzer_On(void)
{
    ledc_set_freq(BUZZER_LEDC_MODE, BUZZER_LEDC_TIMER, BUZZER_FREQ_HZ); /* 音乐结束后恢复报警音调 */
    ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, BUZZER_DUTY_HALF); /* 设占空比寄存器 */
    ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL); /* 生效到硬件 */
}

/** 音乐：按指定频率发声（50% 占空比） */
void Buzzer_SetTone(uint32_t freq_hz)
{
    if (freq_hz < 100)
        freq_hz = 100;
    if (freq_hz > 20000)
        freq_hz = 20000;

    ledc_set_freq(BUZZER_LEDC_MODE, BUZZER_LEDC_TIMER, freq_hz);
    ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, BUZZER_DUTY_HALF);
    ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
}

/** 音乐：停止发声 */
void Buzzer_Silence(void)
{
    Buzzer_Off();
}

/** 关闭 PWM 输出 */
void Buzzer_Off(void)
{
    ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, 0); /* 占空比 0 无输出 */
    ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL); /* 更新硬件停止鸣叫 */
}

/** On → 延时 ms → Off */
void Buzzer_Beep(uint16_t ms)
{
    Buzzer_On();                      /* 打开 PWM */
    vTaskDelay(pdMS_TO_TICKS(ms));    /* 阻塞指定毫秒 */
    Buzzer_Off();                     /* 关闭 PWM */
}

/** 两次短鸣，间隔 100ms */
void Buzzer_BeepTwice(void)
{
    Buzzer_Beep(100);                 /* 第一声 100ms */
    vTaskDelay(pdMS_TO_TICKS(100));   /* 间隔 100ms */
    Buzzer_Beep(100);                 /* 第二声 100ms */
}

/** 三次短鸣（“滴滴滴”），间隔 100ms */
void Buzzer_BeepTriple(void)
{
    Buzzer_Beep(100);
    vTaskDelay(pdMS_TO_TICKS(100));
    Buzzer_Beep(100);
    vTaskDelay(pdMS_TO_TICKS(100));
    Buzzer_Beep(100);
}

/* ---------------- 报警提示音：异步播放 ----------------
 * 三声 = 3×100ms + 2×100ms 间隔 ≈ 500ms。同步播放会把 sensor_task 卡住半秒，
 * MAX30102 的 FIFO 只有 32 深度（100Hz 下 320ms 就溢出），会丢样本。
 * 所以放一次性小任务里播；正在播时忽略新请求，避免叠音。
 * 栈 2KB：只调 Buzzer_On/Off + vTaskDelay。 */
static volatile bool s_seq_busy = false;
static volatile uint8_t s_seq_count = 3;
static volatile uint8_t s_seq_rounds = 1;
static volatile uint16_t s_seq_ms = 100;
static volatile uint16_t s_seq_gap = 100;
static volatile uint16_t s_seq_round_gap = 300;

static void buzzer_seq_task(void *arg)
{
    (void)arg;
    uint8_t n = s_seq_count;
    uint8_t rounds = s_seq_rounds;
    uint16_t ms = s_seq_ms;
    uint16_t gap = s_seq_gap;
    uint16_t round_gap = s_seq_round_gap;

    for (uint8_t r = 0; r < rounds; r++) {
        for (uint8_t i = 0; i < n; i++) {
            Buzzer_On();
            vTaskDelay(pdMS_TO_TICKS(ms));
            Buzzer_Off();
            if (i + 1 < n) {
                vTaskDelay(pdMS_TO_TICKS(gap));
            }
        }
        if (r + 1 < rounds) {
            vTaskDelay(pdMS_TO_TICKS(round_gap));   /* 两组之间停顿，听起来是“滴滴滴—滴滴滴” */
        }
    }

    s_seq_busy = false;
    vTaskDelete(NULL);
}

/* rounds=2、count=3 就是“滴滴滴—滴滴滴”，比原来三声更容易听见 */
static void buzzer_seq_play_n(uint8_t rounds, uint8_t count, uint16_t ms, uint16_t gap, uint16_t round_gap)
{
    if (s_seq_busy) {
        return;                        /* 上一串还没播完，别叠 */
    }
    s_seq_count = count;
    s_seq_rounds = rounds;
    s_seq_ms = ms;
    s_seq_gap = gap;
    s_seq_round_gap = round_gap;
    s_seq_busy = true;

    if (xTaskCreate(buzzer_seq_task, "buzz_seq", 2048, NULL, 4, NULL) != pdPASS) {
        s_seq_busy = false;
        Buzzer_BeepTriple();           /* 建任务失败：同步播，至少能听到 */
    }
}

/* ---------------- 报警文案（给界面弹窗用） ---------------- */
static char s_alert_text[48];
static volatile bool s_alert_ready = false;
static char s_alert_last_key[16];
static uint32_t s_alert_last_tick = 0;

bool Buzzer_TakeAlertText(char *buf, size_t len)
{
    if (!s_alert_ready) {
        return false;
    }
    s_alert_ready = false;
    if (buf != NULL && len > 0) {
        size_t n = strlen(s_alert_text);
        if (n >= len) n = len - 1;
        memcpy(buf, s_alert_text, n);
        buf[n] = '\0';
    }
    return true;
}

/*
*********************************************************************************************************
*	函 数 名: Buzzer_CheckAlertFor
*	功能说明: 检查指定指标是否超过 g_thresholds 上下限，超标则短鸣 + 生成弹窗文案
*	调用时机: 传感器任务里每秒一次、测量收尾一次
*	参    数: scope 决定只查哪一项——测血氧时不再因为旧心率偏高而弹心率报警
*********************************************************************************************************
*/
bool Buzzer_CheckAlertFor(BuzzerAlertScope scope)
{
    bool check_hr   = (scope == BUZZER_ALERT_ALL || scope == BUZZER_ALERT_HR);
    bool check_spo2 = (scope == BUZZER_ALERT_ALL || scope == BUZZER_ALERT_SPO2);
    const char *key = NULL;
    char text[48];
    text[0] = '\0';

    /* 心率/血氧只看“有没有数值”：0 = 没测到，非 0 = 有读数（不要求 *_valid，
     * 因为收尾和重新测量时 valid 会短暂为 false，但屏幕上的数还在）。
     * 但又因为读数现在会长期保留（配"X 分钟前"显示），必须加时效判断：
     * 只对 5 分钟内的读数报警，否则一个历史异常值会每分钟响一次。
     * 时间没校准时按"新鲜"处理，保持原行为。
     * 血压/血糖仍看 valid：它们是手动填的，不判 valid 会反复误报。 */
    uint32_t now_s = (uint32_t)time(NULL);
    bool time_ok = (now_s >= 1577836800u);
    bool hr_fresh = (!time_ok || g_health.heart_rate_time == 0 ||
                     now_s < g_health.heart_rate_time ||
                     (now_s - g_health.heart_rate_time) <= 300u);
    bool spo2_fresh = (!time_ok || g_health.spo2_time == 0 ||
                       now_s < g_health.spo2_time ||
                       (now_s - g_health.spo2_time) <= 300u);

    if (check_hr && hr_fresh && g_health.heart_rate > 0) {
        if (g_health.heart_rate > g_thresholds.hr_high) {
            key = "hr_high";
            snprintf(text, sizeof(text), "心率偏高 %d bpm", g_health.heart_rate);
        } else if (g_health.heart_rate < g_thresholds.hr_low) {
            key = "hr_low";
            snprintf(text, sizeof(text), "心率偏低 %d bpm", g_health.heart_rate);
        }
    }

    if (key == NULL && check_spo2 && spo2_fresh && g_health.spo2 > 0 && g_health.spo2 < g_thresholds.spo2_low) {
        key = "spo2_low";
        snprintf(text, sizeof(text), "血氧偏低 %d%%", g_health.spo2);
    }

    if (key == NULL && scope == BUZZER_ALERT_ALL && g_health.bp_valid) {
        if (g_health.systolic_bp > g_thresholds.sbp_high ||
            g_health.diastolic_bp > g_thresholds.dbp_high) {
            key = "bp_high";
            snprintf(text, sizeof(text), "血压偏高 %d/%d",
                     g_health.systolic_bp, g_health.diastolic_bp);
        } else if (g_health.systolic_bp > 0 && g_health.systolic_bp < g_thresholds.sbp_low) {
            key = "bp_low";
            snprintf(text, sizeof(text), "血压偏低 %d/%d",
                     g_health.systolic_bp, g_health.diastolic_bp);
        }
    }

    /* 温度（AHT20 体表/环境温度）不做本地报警：数据仍上报云平台，由云端按阈值判断。
     * 本地只在测心率/血氧的这次检查里关心心率、血氧（血压/血糖是另一页测/手动填的）。 */

    if (key == NULL && scope == BUZZER_ALERT_ALL && g_health.bs_valid && g_health.blood_sugar > 0.1f) {
        if (g_health.blood_sugar > g_thresholds.bs_high) {
            key = "bs_high";
            snprintf(text, sizeof(text), "血糖偏高 %.1f mmol/L", (double)g_health.blood_sugar);
        } else if (g_health.blood_sugar < g_thresholds.bs_low) {
            key = "bs_low";
            snprintf(text, sizeof(text), "血糖偏低 %.1f mmol/L", (double)g_health.blood_sugar);
        }
    }

    if (key == NULL) {
        return false;
    }

    /* 同一类报警 60 秒内只提醒一次：连续测量时每秒都会判到超标，
     * 不去抖会一直“滴滴滴”、弹窗也一直重开。 */
    uint32_t now = xTaskGetTickCount();
    if (strcmp(key, s_alert_last_key) == 0 &&
        (now - s_alert_last_tick) < pdMS_TO_TICKS(ALERT_DEDUPE_MS)) {
        return true;                   /* 仍然超标，但这次不再响/弹 */
    }
    snprintf(s_alert_last_key, sizeof(s_alert_last_key), "%s", key);
    s_alert_last_tick = now;

    /* 串口留痕：不响时先看这行有没有打出来，
     * 打出来了说明软件判定没问题，问题在蜂鸣器/接线/音量。 */
    ESP_LOGW(TAG, "报警触发 %s：%s（阈值 心率 %d~%d / 血氧≥%d）",
             key, text, g_thresholds.hr_low, g_thresholds.hr_high, g_thresholds.spo2_low);

    /* 文案交给界面弹窗（GUI 定时器 500ms 轮询） */
    snprintf(s_alert_text, sizeof(s_alert_text), "%s", text);
    s_alert_ready = true;

    /* 正在放音乐先停：音乐任务每 20ms 的 Buzzer_Silence() 会把报警音掐断 */
    if (Music_IsPlaying()) {
        Music_Stop();
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    buzzer_seq_play_n(2, 3, 120, 120, 300);   /* 滴滴滴—滴滴滴，异步 */

    return true;
}

/* 兼容旧调用：检查全部指标 */
bool Buzzer_CheckAlert(void)
{
    return Buzzer_CheckAlertFor(BUZZER_ALERT_ALL);
}

/* 未佩戴/未贴紧提醒：手动测心率/血氧时，连续几秒判不到信号就弹窗 + 响一声。
 * 与超标报警（三声）区分开，这里只响一声。60 秒去抖，避免连续测量时反复响。 */
void Buzzer_NoContactAlert(void)
{
    static uint32_t s_no_contact_last = 0;
    uint32_t now = xTaskGetTickCount();
    if ((now - s_no_contact_last) < pdMS_TO_TICKS(ALERT_DEDUPE_MS)) {
        return;
    }
    s_no_contact_last = now;

    snprintf(s_alert_text, sizeof(s_alert_text), "未检测到佩戴，请贴紧手表");
    s_alert_ready = true;

    ESP_LOGW(TAG, "未佩戴提醒：连续判“没信号”，弹窗 + 响一声");

    if (Music_IsPlaying()) {
        Music_Stop();
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    buzzer_seq_play_n(1, 1, 250, 0, 0);   /* 只响一声 250ms，异步不卡 sensor_task */
}

/* 手动试听：设置页“🔊”按钮调用。忽略 60 秒去抖，只播声音不弹窗。 */
void Buzzer_TestAlert(void)
{
    if (Music_IsPlaying()) {
        Music_Stop();
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    ESP_LOGI(TAG, "试听报警音：GPIO%d / %u Hz", BUZZER_PIN, (unsigned)BUZZER_FREQ_HZ);
    buzzer_seq_play_n(1, 3, 150, 120, 0);
}

