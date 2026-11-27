/*
 * 睡前低功耗模式的实现。思路见 Inc/power_mode.h。
 *
 * esp_pm 的用法要点：CONFIG_PM_ENABLE 打开后，esp_pm_configure() 可以在运行期改配置。
 * 正常模式用 max=min=240MHz 且关掉 light sleep，等于没开 PM；
 * 只有进入睡眠模式才切到 80/40MHz + light sleep，把影响范围限制在睡眠期间。
 */
#include "Inc/power_mode.h"
#include "Inc/lcd_init.h"     /* LCD_SetBrightness / LCD_DisplaySleep */
#include "Inc/lv_ui.h"        /* lv_ui_force_screen_on */
#include "Inc/iot_cloud.h"    /* IOT_Wifi_Enable */
#include "Inc/mpu6050.h"      /* 夜间监视模式：只留加速度计判姿态 */
#include "Inc/sleep_stage.h"  /* 深睡判定 */
#include "esp_pm.h"           /* esp_pm_configure */
#include "esp_log.h"          /* ESP_LOGI/W */
#include "lvgl.h"             /* lv_obj_invalidate */

static const char *TAG = "PWR";
static bool s_sleep;          /* 当前是否处于睡眠模式 */
static bool s_wifi_was_on;    /* 进入前射频是否开着（退出时按原状态恢复，别擅自打开） */
static bool s_stage_on;       /* 本次是否在统计深睡（只有睡眠计时在跑才统计） */

bool PWR_SleepModeActive(void)
{
    return s_sleep;
}

/* 把 esp_pm 切到指定档位；失败只告警，不影响功能（只是省不到 CPU 那部分） */
static void pm_apply(int max_mhz, int min_mhz, bool light_sleep)
{
    esp_pm_config_t cfg = {
        .max_freq_mhz = max_mhz,
        .min_freq_mhz = min_mhz,
        .light_sleep_enable = light_sleep,
    };
    esp_err_t err = esp_pm_configure(&cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_pm_configure(%d/%d, sleep=%d) 失败: %s",
                 max_mhz, min_mhz, (int)light_sleep, esp_err_to_name(err));
    }
}

void PWR_SleepModeEnter(void)
{
    if (s_sleep)
        return;
    s_sleep = true;

    /* 1) 面板真睡：先把背光关到 0，再发 Display Off + Sleep In。
     *    只关背光的话，面板控制逻辑和 GRAM 刷新还在吃 2~4mA。 */
    LCD_SetBrightness(0);
    LCD_DisplaySleep(true);

    /* 2) 关射频。这是最大的一笔（常连 WiFi 平均 30~45mA）；
     *    夜间不需要实时上报，起床退出后会重新连上，离线期间的数据由上报队列补传。 */
    s_wifi_was_on = IOT_Wifi_IsEnabled();
    IOT_Wifi_Enable(false);

    /* 3) CPU 降频 + 允许 light sleep。主循环在睡眠模式下是 100ms 一拍，
     *    绝大部分时间没有任何任务就绪，light sleep 能真正生效。 */
    pm_apply(80, 40, true);

    /* 4) 深睡统计：**前提是睡眠页的秒表已经在计时**。
     *    用户点了 ▶ 才说明"他要睡了"，这时才把 MPU 切成只留加速度计的监视模式
     *    （陀螺待机 + 20Hz，3.9mA → 0.5mA 量级），否则只当普通待机，不产生睡眠数据。 */
    s_stage_on = lv_ui_sleep_timer_running();
    if (s_stage_on) {
        MPU6050_SetMonitorMode(true);
        SLEEPSTAGE_Start();
    } else {
        ESP_LOGI(TAG, "睡眠页计时未开始，本次不统计深睡（只做低功耗待机）");
    }

    ESP_LOGI(TAG, "进入睡眠模式（关屏 + 关射频 + 降频浅睡%s）", s_stage_on ? " + 姿态监视" : "");
}

void PWR_SleepModeExit(void)
{
    if (!s_sleep)
        return;
    s_sleep = false;

    /* 先结算睡眠数据并写 NVS：这一步要做 I2C/NVS，放在降频恢复之前更稳。
     * 只有本次真的在统计（睡眠计时开着）才需要结算和恢复 MPU。 */
    if (s_stage_on) {
        SLEEPSTAGE_Stop();
        MPU6050_SetMonitorMode(false);   /* 恢复 125Hz 全开，计步继续用陀螺门控 */
        s_stage_on = false;
    }

    /* 恢复 CPU 档位：后面的面板唤醒要等 120ms，低频率下只会更慢 */
    pm_apply(240, 240, false);

    /* 唤醒面板：Sleep Out 内部固定等 120ms */
    LCD_DisplaySleep(false);

    /* Sleep In 期间 GRAM 内容不保证保留，整屏强制重绘一次 */
    lv_obj_invalidate(lv_screen_active());

    /* 亮度 / 触摸使能 / 自动息屏计时交回 UI 层统一恢复 */
    lv_ui_force_screen_on();

    /* 射频按进入前的状态恢复：原来开着才重连，用户自己关的就别擅自打开。
     * 重连走完整的槽位轮询，夜里攒下的数据由上报队列逐条补传。 */
    if (s_wifi_was_on) {
        IOT_Wifi_AutoConnect();
    }

    ESP_LOGI(TAG, "退出睡眠模式");
}
