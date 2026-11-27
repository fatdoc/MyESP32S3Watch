/*
 * 可穿戴端主流程：开机动画、FreeRTOS sensor_task、触摸/按键、UI 与计步。
 *
 * sensor_task：g_health.measuring 为真时，按当前页面采集 MAX30102 FIFO → Health_FeedPPG，
 *   定时调用 Health_CalcHrSpo2Live 等；体温页调 Health_MeasureTemperature；详见函数内注释。
 * 主循环（LCD_DEMO）：UI_LOOP_PERIOD_MS 同 LV_PORT_TICK_MS；LVGL 合成节奏由 CONFIG_LV_DEF_REFR_PERIOD
 *   与 lv_conf.h 的 LV_DEF_REFR_PERIOD 一致；实际 FPS 受整屏/脏区 SPI 写入耗时限制。
 *
 * 宏：MEAS_DURATION_MS 单次测量目标时长；MEAS_HISTORY_SIZE 去极值均值窗口。
 * 调参：AI_Read.md 第 5.6 节（测量会话）
 *
 * 逐行注释：主流程与 sensor_task 内关键语句已用中文标注意图；极长重复分支从略。
 */
/* 头文件：本模块接口、外设、LVGL、FreeRTOS、日志 */
#include "Inc/lcd_demo.h"   /* LCD_DEMO 声明 */
#include "Inc/lcd.h"        /* LCD API；boot_splash_rgb565 / BOOT_SPLASH_IMG_* 见 lcd.h 声明 */
#include "Inc/lcd_init.h"   /* LCD 分辨率宏 */
#include "Inc/hw_i2c.h"     /* 总线先于传感器初始化 */
#include "Inc/cst816.h"     /* 触摸轮询 */
#include "Inc/button.h"     /* 物理键 */
#include "Inc/ui.h"         /* 页面与触摸/按键路由 */
#include "Inc/lv_ui.h"      /* lv_ui_handle_gesture（GUI Guider 滑动手势导航） */
#include "Inc/health.h"      /* g_health、PPG 喂养 */
#include "Inc/max30102.h"   /* PPG FIFO */
#include "Inc/aht20.h"      /* 体温/湿度（sensor_task） */
#include "Inc/mpu6050.h"    /* 计步 */
#include "Inc/buzzer.h"     /* 阈值报警 */
#include "Inc/music.h"      /* 蜂鸣器音乐（起风了 / 晴天） */
#include "Inc/fall_detect.h" /* 跌倒检测 + 跌倒报警 */
#include "Inc/battery.h"    /* 电量 */
#include "Inc/iot_cloud.h"  /* 上云初始化 */
#include "Inc/weather.h"    /* 天气：读 NVS 缓存/经纬度 */
#include "Inc/lv_port.h"    /* LV_PORT_TICK_MS 与主循环对齐 */
#include <stdio.h>          /* printf 调试 */
#include "lvgl.h"           /* lv_timer_handler */
#include "freertos/FreeRTOS.h" /* 任务与调度 */
#include "freertos/task.h"  /* xTaskCreate、vTaskDelay */
#include "Inc/power_mode.h"  /* 睡前低功耗模式 */
#include "Inc/sleep_stage.h" /* 深睡判定：由睡眠模式里的姿态采样驱动 */
#include "esp_log.h"        /* ESP_LOG* */

/* 主界面节拍（同 lv_port）；约 60Hz 见 sdkconfig 中 LV_DEF_REFR_PERIOD */
#define UI_LOOP_PERIOD_MS  LV_PORT_TICK_MS

#define MEAS_DURATION_HR_MS    10000  /* MAX30101 绿光心率页：10 秒（绿光抗运动，出结果快） */
#define MEAS_DURATION_SPO2_MS  20000  /* MAX30101 血氧页：20 秒（ratio-of-ratios 对运动极敏感，要更久更稳） */
#define MEAS_DURATION_MS       12000  /* MAX30102 红+红外模式：心率/血氧/其它统一 12 秒 */

/* 本轮该测多久：MAX30101 绿光心率 10s、血氧 20s；MAX30102 统一 12s */
static uint32_t meas_duration_ms(void)
{
#if MAX30101_USE_GREEN
    if (UI_GetPage() == PAGE_HR_SPO2)
        return (Health_GetMeasTarget() == MEAS_TARGET_SPO2) ? MEAS_DURATION_SPO2_MS
                                                            : MEAS_DURATION_HR_MS;
#endif
    return MEAS_DURATION_MS;
}

#define MEAS_HISTORY_SIZE  8      /* 有效样本滑窗长度，用于测量结束前去极值平均 */

/* ---------- 提前收尾（"不用死等固定秒数，又快又好"） ----------
 * 连续几次实时结果都稳定就结束本轮，不必跑满上面的时长；不满足就照旧等到时长上限。
 *   心率：绿光 3.5s / 红光 5s 起判，最近 4 次极差 ≤8bpm
 *   血氧：9s 起判（必须先过 6s 满窗），最近 5 次极差 ≤2%
 * 极差门槛就是"好"的保证：数值还在跳就不收尾。 */
#if MAX30101_USE_GREEN
#define MEAS_EARLY_HR_MS        3500u
#else
#define MEAS_EARLY_HR_MS        5000u
#endif
#define MEAS_EARLY_SPO2_MS      9000u
#define MEAS_EARLY_HR_N         4
#define MEAS_EARLY_HR_SPREAD    8
#define MEAS_EARLY_SPO2_N       5
#define MEAS_EARLY_SPO2_SPREAD  2

/* 整型去极值平均，抑毛刺 */
static int average_trim_int(const int *arr, int count)
{
    /* 无样本直接返回 0，避免后续除零 */
    if (count <= 0) return 0;
    /* 单样本/双样本无法去极值，直接退化为原值或平均 */
    if (count == 1) return arr[0];
    if (count == 2) return (arr[0] + arr[1]) / 2;
    /* 先定位最小值与最大值下标 */
    int imin = 0, imax = 0;
    /* 与首元素比较，更新最小/最大下标 */
    for (int i = 1; i < count; i++) {
        if (arr[i] < arr[imin]) imin = i;
        if (arr[i] > arr[imax]) imax = i;
    }
    /* 汇总除最小/最大外的中间样本，抑制毛刺 */
    int sum = 0;
    for (int i = 0; i < count; i++)
        if (i != imin && i != imax) sum += arr[i];
    /* 去极值后的均值，作为最终稳定结果 */
    return sum / (count - 2);
}

/* 浮点去极值平均 */
static float average_trim_float(const float *arr, int count)
{
    /* 与整型版本一致：边界样本直接返回，避免无意义去极值 */
    if (count <= 0) return 0.f;
    if (count == 1) return arr[0];
    if (count == 2) return (arr[0] + arr[1]) * 0.5f;
    /* 找到极值位置，后续剔除 */
    int imin = 0, imax = 0;
    /* 与首元素比较，更新最小/最大下标 */
    for (int i = 1; i < count; i++) {
        if (arr[i] < arr[imin]) imin = i;
        if (arr[i] > arr[imax]) imax = i;
    }
    /* 累加非极值元素 */
    float sum = 0;
    for (int i = 0; i < count; i++)
        if (i != imin && i != imax) sum += arr[i];
    /* 保留中间分布的均值，减少随机波动 */
    return sum / (float)(count - 2);
}

/* 最近 n 个历史值是否都挤在 max_spread 以内（不够 n 个就算不稳定） */
static bool hist_recent_stable(const int *arr, int count, int n, int max_spread)
{
    if (n <= 0 || count < n) return false;
    int mn = arr[count - 1], mx = arr[count - 1];
    for (int i = 1; i < n; i++) {
        int v = arr[count - 1 - i];
        if (v < mn) mn = v;
        if (v > mx) mx = v;
    }
    return (mx - mn) <= max_spread;
}

static void push_hist_int(int *arr, int *count, int value)
{
    if (*count < MEAS_HISTORY_SIZE) {
        arr[*count] = value;
        (*count)++;
        return;
    }

    for (int i = 0; i < MEAS_HISTORY_SIZE - 1; i++) {
        arr[i] = arr[i + 1];
    }
    arr[MEAS_HISTORY_SIZE - 1] = value;
}

static void push_hist_float(float *arr, int *count, float value)
{
    if (*count < MEAS_HISTORY_SIZE) {
        arr[*count] = value;
        (*count)++;
        return;
    }

    for (int i = 0; i < MEAS_HISTORY_SIZE - 1; i++) {
        arr[i] = arr[i + 1];
    }
    arr[MEAS_HISTORY_SIZE - 1] = value;
}


/* 开机动画配色（RGB565）：医疗/科技风，点阵字仅能通过底色与对比度「显精致」 */
#define BOOT_SCR_BG     0xD75D /* 全屏：浅冷灰，比纯灰更干净 */
#define BOOT_CARD_BG    WHITE  /* 中间卡片 */
#define BOOT_BAR_TOP    0x663F /* 标题条上沿 2px：亮青绿强调线 */
#define BOOT_BAR_BG     0x2474 /* 标题条：深藏青，配浅色字 */
#define BOOT_TITLE_FG   0xFFDF /* 标题字：象牙白，比 0xFFFF 略柔、仍清晰 */
#define BOOT_CARD_PAD_X 6u     /* 卡片左右内边距（像素） */

/* ---------- 开机标题：同一套字体，按比例字距排版 ----------
 * ASCII 字面只有 11~12px 宽，若按 24px 步进会显得字距极散；
 * 汉字保持 24px 步进，ASCII 用 16px（字面约 12px + 4px 间隙）。绘制用 mode=1（只画前景点、不写背景），
 * 所以即使步进小于 24px 也不会把相邻字的笔画擦掉。 */
#define BOOT_TITLE_ASCII_ADV 16u
#define BOOT_TITLE_CN_ADV    24u

static uint16_t boot_title_width(const uint8_t *s)
{
    uint16_t w = 0;
    while (*s != 0) {
        if (*s < 0x80) { w += BOOT_TITLE_ASCII_ADV; s += 1; }
        else           { w += BOOT_TITLE_CN_ADV;    s += 3; }   /* 本项目汉字均 3 字节 */
    }
    return w;
}

static void boot_draw_title(uint16_t x, uint16_t y, const uint8_t *s, uint16_t fc, uint16_t bc)
{
    while (*s != 0) {
        if (*s < 0x80) {
            LCD_ShowChinese24x24(x, y, (uint8_t *)s, fc, bc, 24, 1);
            x += BOOT_TITLE_ASCII_ADV;
            s += 1;
        } else {
            LCD_ShowChinese24x24(x, y, (uint8_t *)s, fc, bc, 24, 1);
            x += BOOT_TITLE_CN_ADV;
            s += 3;
        }
    }
}

/* 开机动画：居中插画（RGB565 取模）+ 底部系统标题；须用 24 点阵（字在 tfont24，tfont16 仅 5 个演示字） */
static void draw_boot_splash(void)
{
    /* 标题全部来自根目录同一套字体（ZiTiQuanWeiJunHeiW22），字模都在 tfont24：
     * 汉字「健康手表」+ ASCII「ESP32」都已补进去。 */
    const uint8_t title[] = "ESP32健康手表";
    const uint16_t ch_size = 24;
    const uint16_t img_x = (uint16_t)((SCREEN_WIDTH - BOOT_SPLASH_IMG_W) / 2);
    const uint16_t img_y = 10u;  /* 顶边距略增，呼吸感 */
    const uint16_t bar_y0 = (uint16_t)(img_y + BOOT_SPLASH_IMG_H + 8u);
    const uint16_t bar_h = (uint16_t)(ch_size + 14u); /* 条高略大于字高，字垂直居中 */
    const uint16_t bar_y1 = (uint16_t)(bar_y0 + bar_h - 1u);
    const uint16_t text_y = (uint16_t)(bar_y0 + (bar_h - ch_size) / 2u);

    LCD_Fill(0, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1, (uint16_t)BOOT_SCR_BG);

    /* 白卡片略缩进，与全屏底形成层次 */
    LCD_Fill(BOOT_CARD_PAD_X, img_y - 3u, SCREEN_WIDTH - 1u - BOOT_CARD_PAD_X, bar_y1 + 6u,
             (uint16_t)BOOT_CARD_BG);

    LCD_ShowPicture(img_x, img_y, BOOT_SPLASH_IMG_W, BOOT_SPLASH_IMG_H, boot_splash_rgb565);

    /* 细强调线 + 深色标题条，浅色字（mode0 的 bc 须与条同色以免白块） */
    LCD_Fill(BOOT_CARD_PAD_X + 2u, (uint16_t)(bar_y0 - 2u), SCREEN_WIDTH - 1u - BOOT_CARD_PAD_X - 2u,
             (uint16_t)(bar_y0 - 1u), (uint16_t)BOOT_BAR_TOP);
    LCD_Fill(BOOT_CARD_PAD_X + 2u, bar_y0, SCREEN_WIDTH - 1u - BOOT_CARD_PAD_X - 2u, bar_y1,
             (uint16_t)BOOT_BAR_BG);

    const uint16_t tw = boot_title_width(title);
    uint16_t tx = 0;
    if (tw < SCREEN_WIDTH)
        tx = (uint16_t)((SCREEN_WIDTH - tw) / 2);
    boot_draw_title(tx, text_y, title, (uint16_t)BOOT_TITLE_FG, (uint16_t)BOOT_BAR_BG);
}

/* 串口打印该阶段 g_health 生理量 */
static void log_measurement_values(const char *phase)
{
    ESP_LOGI("MEAS", "%s BPM=%d SpO2=%d%% BP=%d/%d BS=%.1f mmol/L",
             phase,
             g_health.heart_rate,
             g_health.spo2,
             g_health.systolic_bp,
             g_health.diastolic_bp,
             (double)g_health.blood_sugar);
}
/*
 * 传感器后台任务（优先级 5）：计步在 LCD_DEMO；测量时读 MAX30102 写 g_health；
 * 体温页阻塞测温一次；非测量时短延时休眠。
 */
/* 测量提示音统一走独立小任务：
 *   1) 不阻塞采样循环（BeepTwice 要 300ms，放主循环里会让 FIFO 溢出）；
 *   2) 放音乐时先把音乐停掉——音乐任务每 20ms 会 Buzzer_Silence()，
 *      直接把提示音掐断，听起来就是“不响”。
 * 栈 3KB（要跑 ESP_LOGI 的格式化）；万一内存紧没创建成功，退回同步调用，至少能响。 */
static void meas_beep_task(void *arg)
{
    bool twice = ((uintptr_t)arg != 0);

    if (Music_IsPlaying()) {
        Music_Stop();
        vTaskDelay(pdMS_TO_TICKS(40));   /* 等音乐任务走完停止流程、让出 PWM */
    }

    if (twice) {
        Buzzer_BeepTwice();
    } else {
        Buzzer_Beep(120);
    }

    ESP_LOGI("SENSOR", "测量提示音：%s（GPIO15）", twice ? "两声" : "一声");
    vTaskDelete(NULL);
}

static void meas_beep(bool twice)
{
    if (xTaskCreate(meas_beep_task, "meas_beep", 3072,
                    (void *)(uintptr_t)(twice ? 1 : 0), 4, NULL) != pdPASS) {
        ESP_LOGW("SENSOR", "提示音任务创建失败，同步播放");
        if (twice) {
            Buzzer_BeepTwice();
        } else {
            Buzzer_Beep(120);
        }
    }
}

/* 当前该报哪一类：心率页只报心率、血氧页只报血氧，其他页照旧全部检查。
 * 这样测血氧时不会因为上一次心率偏高而弹“心率偏高”。 */
static BuzzerAlertScope alert_scope_now(void)
{
    if (UI_GetPage() == PAGE_HR_SPO2)
        return (Health_GetMeasTarget() == MEAS_TARGET_SPO2) ? BUZZER_ALERT_SPO2
                                                            : BUZZER_ALERT_HR;
    return BUZZER_ALERT_ALL;
}

/* 测量收尾提示音：一律“两声”。
 *   - 指标超阈值 → Buzzer_CheckAlertFor() 已经响过两声报警，不再叠加（否则成四声）；
 *   - 正常且有结果 → 两声（100ms + 100ms），手动和自动检测都响；
 *   - 完全没结果 → 不响，避免让人以为测到了。 */
static void meas_done_feedback(bool auto_mode, bool first_beep_done)
{
    (void)auto_mode;   /* 自动检测以前不响，现在也响；参数保留以便以后区分 */
    if (Buzzer_CheckAlertFor(alert_scope_now())) {
        return;
    }
    /* 不报警时打一行“为什么没报”，和报警时的 ALERT 日志配对，
     * 现场排查不用再猜是没测到、还是阈值没生效。 */
    ESP_LOGI("SENSOR", "测量结束未报警：HR=%d(阈值 %d~%d) SpO2=%d(下限 %d)",
             g_health.heart_rate, g_thresholds.hr_low, g_thresholds.hr_high,
             g_health.spo2, g_thresholds.spo2_low);
    /* 心率/血氧页在"第一次显示出数值"那一刻已经响过一声了，收尾不再响——
     * 用户要的是"每次测量只在出数时响一次"。其他页（血压/血糖）仍走两声收尾。 */
    if (first_beep_done) {
        return;
    }
    /* 只认"本轮目标指标"确实有效：测血氧时心率可能还挂着上次的 hr_valid，
     * 不判目标就会在"没测到血氧"的情况下也响两声。 */
    bool target_valid = (Health_GetMeasTarget() == MEAS_TARGET_SPO2)
                            ? g_health.spo2_valid
                            : g_health.hr_valid;
    if (target_valid) {
        meas_beep(true);
    }
}

static void sensor_task(void *arg)
{
    /* 后台传感器任务启动即初始化硬件 I2C 总线 */
    esp_err_t i2c_ret = HW_I2C_Init();
    if (i2c_ret != ESP_OK) {
        ESP_LOGE("SENSOR", "硬件 I2C 初始化失败: %d", i2c_ret);
        /* 初始化失败无法继续采集，直接销毁任务 */
        vTaskDelete(NULL);
        return;
    }

    /* 串口：初始化阶段开始 */
    ESP_LOGI("SENSOR", "=== 传感器初始化开始 ===");
    /* 共用一条硬件 I2C，按序初始化各传感器 */
    ESP_LOGI("SENSOR", "初始化 MAX30102（心率/血氧）...");
    MAX30102_Init();
    MAX30102_Shutdown();   /* 平时不测时关掉 LED，省电；点“开始检测”时才唤醒 */
    ESP_LOGI("SENSOR", "初始化 AHT20（体温/湿度）...");
    AHT20_Init();
    ESP_LOGI("SENSOR", "初始化 MPU6050（陀螺仪/计步）...");
    MPU6050_Init();
    /* 串口：初始化阶段结束 */
    ESP_LOGI("SENSOR", "=== 传感器初始化完成 ===");
    /* 跨轮次：本轮起点 tick、距上次运算的 FIFO 样本数、是否已开测 */
    static uint32_t meas_start_tick = 0;
    static int samples_since_calc = 0;
    static bool fifo_cleared = false;
    static bool s_meas_beeped = false;   /* 手动连续测量：第一次出数只提示一次 */
    /* 常驻循环：按 measuring / auto_measuring 与各页类型采集或休眠 */
    while (1) {
        /* 睡眠模式：停掉 AHT20 定时读取与 MAX30102 轮询。
         * 这里不采集是有意的——夜里没人看病温，而每 2 秒一次 I2C 会不断把 CPU
         * 从 light sleep 里叫醒，是这条降耗路径上最容易被忽略的漏点。 */
        if (PWR_SleepModeActive()) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        bool meas_active = (g_health.measuring || g_health.auto_measuring);
        static bool s_was_active = false;

        /* 测量全程保持 WiFi 联网：周期上报照常发，网页/App 能实时看到数值。
         * （以前这里会关射频降噪，实测影响很小，已移除。） */
        if (!meas_active && s_was_active) {
            /* 连续测量停了：关灯省电（值保留在 g_health 里继续显示） */
            MAX30102_Shutdown();
        }
        s_was_active = meas_active;

        /* 手动测量和自动检测都没开：本任务休眠让步 */
        if (!meas_active) {
            meas_start_tick = 0;   /* 下次再测时从 0 识别“新一轮” */
            /* 空闲时每 2s 读一次 AHT20：首页/体温页显示的就是实时温湿度 */
            static TickType_t last_env_tick = 0;
            TickType_t now_tick = xTaskGetTickCount();
            if (last_env_tick == 0 || (now_tick - last_env_tick) >= pdMS_TO_TICKS(2000)) {
                last_env_tick = now_tick;
                Health_MeasureTemperature();
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        /* 手动点“开始检测”时（measuring false→true）把本轮计时清零，
         * 避免和自动检测共用同一个起点导致手动测量被提前结束 */
        static bool s_prev_measuring = false;
        if (g_health.measuring && !s_prev_measuring) {
            meas_start_tick = 0;
            samples_since_calc = 0;
            fifo_cleared = false;
            s_meas_beeped = false;
        }
        s_prev_measuring = g_health.measuring;

        /* 自动检测：不管当前打开哪一页，都按心率/血氧流程跑 */
        bool auto_mode = (!g_health.measuring && g_health.auto_measuring);
        PageID page = auto_mode ? PAGE_HR_SPO2 : UI_GetPage();
        /* 心率/血氧页手动测量：结果稳定就提前收尾（见下面的 MEAS_EARLY_*），
         * 一直不稳才会一直测到用户点"停止"。自动检测和血压/血糖页仍按时长兜底。 */
        bool manual_cont = g_health.measuring && (page == PAGE_HR_SPO2);
        /* 心率/血氧/血压/血糖共用滑窗与已写入条数 */
        static int hr_hist[MEAS_HISTORY_SIZE], spo2_hist[MEAS_HISTORY_SIZE];
        static int sbp_hist[MEAS_HISTORY_SIZE], dbp_hist[MEAS_HISTORY_SIZE];
        static float bs_hist[MEAS_HISTORY_SIZE];
        static int hr_hist_count = 0;
        static int spo2_hist_count = 0;
        /* 已经计入历史的实时结果序号：避免"这次没出数"时把上一次的旧值重复塞进滑窗，
         * 否则滑窗看起来永远"稳定"，提前收尾会误判。 */
        static uint32_t last_hr_seq = 0, last_spo2_seq = 0;
        static int bp_hist_count = 0;
        static int bs_hist_count = 0;
        /* 本轮首次进入测量态：打起点并清空滑窗与 FIFO 标志 */
        if (meas_start_tick == 0) {
            /* meas_start_tick==0 表示本轮第一次循环：打时间戳并清空滑窗 */
            meas_start_tick = xTaskGetTickCount();
            samples_since_calc = 0;
            hr_hist_count = 0;
            spo2_hist_count = 0;
            bp_hist_count = 0;
            bs_hist_count = 0;
            fifo_cleared = false;
            /* 只把本轮之后的新结果计入历史（旧值不算） */
            last_hr_seq = g_health.hr_seq;
            last_spo2_seq = g_health.spo2_seq;
        }
        /* 本轮测量开始以来经过的 tick */
        TickType_t elapsed_ticks = xTaskGetTickCount() - meas_start_tick;
        /* 硬超时：防止异常卡死在 MEAS_RUNNING；比正常收尾晚 1 秒，
         * 否则 12000ms 到点时这里先命中，下面的正常收尾（含蜂鸣预警）永远轮不到 */
        if (!manual_cont && elapsed_ticks > pdMS_TO_TICKS(meas_duration_ms() + 1000)) {
            if (hr_hist_count > 0 || spo2_hist_count > 0 || bp_hist_count > 0 || bs_hist_count > 0) {
                /* 优先使用“历史滑窗去极值均值”作为最终值，稳定性更高 */
                if (hr_hist_count > 0) {
                    int hr_avg = average_trim_int(hr_hist, hr_hist_count);
                    /* 历史里可能混有改上限之前的旧值，收尾时再卡一次 */
                    if (hr_avg > Health_GetHrMax()) hr_avg = Health_GetHrMax();
                    if (hr_avg < Health_GetHrMin()) hr_avg = Health_GetHrMin();
                    g_health.heart_rate = hr_avg;
                    g_health.hr_valid = true;
                }
                if (spo2_hist_count > 0) {
                    g_health.spo2 = average_trim_int(spo2_hist, spo2_hist_count);
                    g_health.spo2_valid = true;
                }
                if (bp_hist_count > 0) {
                    g_health.systolic_bp = average_trim_int(sbp_hist, bp_hist_count);
                    g_health.diastolic_bp = average_trim_int(dbp_hist, bp_hist_count);
                    g_health.bp_valid = true;
                }
                if (bs_hist_count > 0) {
                    g_health.blood_sugar = average_trim_float(bs_hist, bs_hist_count);
                    g_health.bs_valid = true;
                }
            } else {
                /* 没有历史样本时回退到一次性计算，尽量给出结果 */
                if (Health_GetPpgCount() >= PPG_MIN_ANALYSIS_SAMPLES) {
                    Health_CalcHrSpo2();
                    /* 血压页、血糖页在 HR/SpO2 后再估 */
                    if (page == PAGE_BP) Health_EstimateBP();
                    if (page == PAGE_BS) Health_EstimateBS();
                }
            }
            /* PPG 类页：心率/血氧保留读数，只清派生的血压/血糖 */
            if (page == PAGE_HR_SPO2 || page == PAGE_BP || page == PAGE_BS) {
                /* 心率/血氧不清零：保留最后读数 + 时间戳，UI 用"X 分钟前"表示新旧，
                 * 超过 24 小时才隐藏。以前这里"无效就清零"，导致测过一次、滑一下就没了。 */
                if (g_health.spo2 > 100) g_health.spo2 = 100;
                if (page == PAGE_BP && !g_health.bp_valid) { g_health.systolic_bp = 0; g_health.diastolic_bp = 0; }
                if (page == PAGE_BS && !g_health.bs_valid) { g_health.blood_sugar = 0; }
            }
            /* 超时收尾：结束测量、清进度、打日志、延时再循环 */
            if (!auto_mode || !g_health.measuring) UI_SetMeasState(MEAS_DONE);
            if (auto_mode) g_health.auto_result = (g_health.heart_rate > 0 || g_health.spo2 > 0);
            g_health.measuring = false;
            g_health.auto_measuring = false;
            g_health.display_progress = 0;
            log_measurement_values("DONE(timeout)");
            Health_SaveLastVital();       /* 收尾把最后读数落 Flash */
            MAX30102_Shutdown();       /* 测完关灯省电 */
            meas_start_tick = 0;
            meas_done_feedback(auto_mode, s_meas_beeped);
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        /* 心率/血压/血糖页：读 FIFO 喂 PPG，满一缓冲算一次 */
        if (page == PAGE_HR_SPO2 || page == PAGE_BP || page == PAGE_BS) {
            /* FIFO 诊断日志整次测量只打一次 */
            static bool fifo_debug_done = false;
            if (!MAX30102_IsReady()) {
                /* 关键传感器离线：本轮终止。心率/血氧的历史读数保留
                 *（测过就该一直有），其余派生值照旧清空。 */
                g_health.systolic_bp = 0;
                g_health.diastolic_bp = 0;
                g_health.blood_sugar = 0;
                g_health.hr_valid = false;
                g_health.spo2_valid = false;
                g_health.bp_valid = false;
                g_health.bs_valid = false;
                /* MAX30102 不可用：同样走结束测量与复位路径 */
                if (!auto_mode || !g_health.measuring) UI_SetMeasState(MEAS_DONE);
                if (auto_mode) g_health.auto_result = false;
                g_health.measuring = false;
                g_health.auto_measuring = false;
                g_health.display_progress = 0;
                log_measurement_values("DONE(no max30102)");
                meas_start_tick = 0;
                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }
            /* 首轮尚未启测：开 FIFO 并允许后续诊断打印 */
            if (samples_since_calc == 0 && !fifo_cleared) {
                MAX30102_Wakeup();             /* 从关灯状态唤醒 */
                MAX30102_StartMeasurement();   /* 首次进入本页时启动采集 */
#if MAX30101_USE_GREEN
                /* 心率只点绿光、血氧只点红+红外（StartMeasurement 会重置 LED，必须之后调） */
                MAX30102_SetGreenOnly(Health_GetMeasTarget() == MEAS_TARGET_HR);
#endif
                fifo_cleared = true;
                fifo_debug_done = false;
            }
            /* 由已运行时间折算剩余秒，钳位 0~10 供界面倒计时 */
            {
                /* 连续测量没有"剩余时间"，用 -1 表示"持续测量中"，UI 显示"持续"；
                 * 否则显示倒计时。 */
                if (manual_cont) {
                    g_health.display_progress = -1;
                } else {
                    uint32_t elapsed_ms = (uint32_t)(elapsed_ticks * portTICK_PERIOD_MS);
                    int remaining_sec = (int)((meas_duration_ms() - elapsed_ms + 999) / 1000);
                    if (remaining_sec < 0) remaining_sec = 0;
                    if (remaining_sec > 20) remaining_sec = 20;   /* 血氧最长 20 秒 */
                    g_health.display_progress = remaining_sec;
                }
            }
            /* 读取 FIFO 并喂入健康算法 */
            uint8_t n = MAX30102_GetNumSamples(); /* 当前可读样本个数 */
            uint32_t last_ir = 0;
            if (n > 0) {
                /* 每轮最多吃 16 包 FIFO，兼顾实时性与任务占用 */
                int read_samples = 0;
                for (uint8_t i = 0; i < n && i < 32; i++) {   /* 一次最多读空整个 FIFO（32 样本） */
                    /* 读一包 FIFO，红/红外喂入健康算法缓冲 */
                    MAX30102_FifoData fd;
                    MAX30102_ReadFifo(&fd);
                    Health_FeedPPG(fd.red, fd.ir, fd.green);
                    last_ir = fd.ir;
                    read_samples++;
                }
                samples_since_calc += read_samples;

                /* ---- 自动增益 ----
                 * 模块亮度差别很大：太亮时 DC 顶到 262144、AC 占比失真，算法会一直
                 * 判 signal_unstable / ppg_too_flat，界面永远“加载中”。
                 * 这里按红外原始值换档（每档 5mA，只改运行时电流，不写 NVS）。
                 * 换档后必须清 PPG 窗口，否则 DC 台阶会被当成脉搏。 */
                {
                    static int ag_hi = 0, ag_lo = 0;
                    bool ag_enabled = true;
#if MAX30101_USE_GREEN
                    /* 绿光模式测心率时红/红外是关的，IR 恒为 0：
                     * 不排除这种情况，自动增益会一直判"太暗"把电流拉满。 */
                    if (UI_GetPage() == PAGE_HR_SPO2 && Health_GetMeasTarget() == MEAS_TARGET_HR)
                        ag_enabled = false;
#endif
                    if (!ag_enabled)            { ag_hi = 0; ag_lo = 0; }
                    else if (last_ir > 120000u) { ag_hi++; ag_lo = 0; }
                    else if (last_ir < 2000u)   { ag_lo++; ag_hi = 0; }
                    else                        { ag_hi = 0; ag_lo = 0; }

                    if (ag_hi >= 25) {          /* 约 0.5 秒持续过亮 */
                        int ma = MAX30102_GetGreenDriveMa();
                        if (ma > 5) {
                            MAX30102_SetLedMaRuntime(ma - 5);
                            Health_ClearPpgBuffer();
                            ESP_LOGW("SENSOR", "信号过亮（IR=%u），LED 电流降到 %dmA",
                                     (unsigned)last_ir, MAX30102_GetGreenDriveMa());
                        }
                        ag_hi = 0;
                    } else if (ag_lo >= 150) {  /* 约 3 秒持续偏暗才升档，避免接触抖动来回跳 */
                        int ma = MAX30102_GetGreenDriveMa();
                        if (ma < 20) {
                            MAX30102_SetLedMaRuntime(ma + 5);
                            Health_ClearPpgBuffer();
                            ESP_LOGW("SENSOR", "信号偏弱（IR=%u），LED 电流升到 %dmA",
                                     (unsigned)last_ir, MAX30102_GetGreenDriveMa());
                        }
                        ag_lo = 0;
                    }
                }
            } else if (elapsed_ticks >= pdMS_TO_TICKS(3000) && Health_GetPpgCount() == 0 && !fifo_debug_done) {
                /* 3 秒仍无样本时打印 FIFO 诊断，便于排查接线/寄存器配置 */
                MAX30102_DebugFifoStatus();
                fifo_debug_done = true;
            }
            /* 满一缓冲且已有足够采样时做一次实时计算 */
            if (samples_since_calc >= PPG_LIVE_CALC_STRIDE && Health_GetPpgCount() >= PPG_MIN_ANALYSIS_SAMPLES) {
                /* 实时心率血氧；血压/血糖页再估测。
                 * 注意：这里不再"只保留目标指标"——测血氧时把心率清零会让
                 * 心率页变成 --，和"测过就一直有数据"冲突。 */
                Health_CalcHrSpo2Live();

                /* 连续测量中也要判报警：超标就“滴滴滴”+ 弹窗。
                 * 每秒最多查一次（Buzzer_CheckAlertFor 内部还有 60 秒同类去抖），
                 * 三声提示音是异步播的，不会卡住这里。 */
                {
                    static uint32_t last_alert_chk = 0;
                    uint32_t now_chk = xTaskGetTickCount();
                    if (now_chk - last_alert_chk >= pdMS_TO_TICKS(1000)) {
                        last_alert_chk = now_chk;
                        Buzzer_CheckAlertFor(alert_scope_now());
                        /* 未佩戴/未贴紧：手动测心率/血氧时弹窗 + 响一声（自动检测不提醒，避免后台突然响铃） */
                        if (g_health.measuring && page == PAGE_HR_SPO2 && Health_IsNoContact())
                            Buzzer_NoContactAlert();
                    }
                }
                /* 心率/血氧页：本轮第一次**显示出数值**的同一时刻响一声，之后不再响。
                 * 这里必须用 meas_hr_seen / meas_spo2_seen（本轮标志），
                 * 不能用心率/血氧的数值——那是上一次的读数，点开始就会误响。 */
                if (g_health.measuring && page == PAGE_HR_SPO2 && !s_meas_beeped &&
                    (g_health.meas_hr_seen || g_health.meas_spo2_seen)) {
                    s_meas_beeped = true;
                    meas_beep(false);        /* 一声（原来两声）*/
                    /* 边测边传：第一次拿到结果就立刻上传一条，不用等下一个上报周期
                     *（离线时会自动进补传队列，不会丢） */
                    IOT_Cloud_Report_Now();
                }
                /* 血压/血糖页追加实时估测 */
                if (page == PAGE_BP) Health_EstimateBPLive();
                if (page == PAGE_BS) Health_EstimateBSLive();
                if (g_health.hr_seq != last_hr_seq) {
                    last_hr_seq = g_health.hr_seq;
                    if (g_health.heart_rate >= 50 && g_health.heart_rate <= 120) {
                        push_hist_int(hr_hist, &hr_hist_count, g_health.heart_rate);
                    }
                }
                if (g_health.spo2_seq != last_spo2_seq) {
                    last_spo2_seq = g_health.spo2_seq;
                    if (g_health.spo2 >= 88 && g_health.spo2 <= 100) {
                        push_hist_int(spo2_hist, &spo2_hist_count, g_health.spo2);
                    }
                }
                if (page == PAGE_BP &&
                    g_health.systolic_bp > 0 &&
                    g_health.diastolic_bp > 0) {
                    if (bp_hist_count < MEAS_HISTORY_SIZE) {
                        sbp_hist[bp_hist_count] = g_health.systolic_bp;
                        dbp_hist[bp_hist_count] = g_health.diastolic_bp;
                        bp_hist_count++;
                    } else {
                        for (int i = 0; i < MEAS_HISTORY_SIZE - 1; i++) {
                            sbp_hist[i] = sbp_hist[i + 1];
                            dbp_hist[i] = dbp_hist[i + 1];
                        }
                        sbp_hist[MEAS_HISTORY_SIZE - 1] = g_health.systolic_bp;
                        dbp_hist[MEAS_HISTORY_SIZE - 1] = g_health.diastolic_bp;
                    }
                }
                if (page == PAGE_BS &&
                    g_health.blood_sugar >= 3.0f &&
                    g_health.blood_sugar <= 8.0f) {
                    push_hist_float(bs_hist, &bs_hist_count, g_health.blood_sugar);
                }
                /* 扣减本批已参与计算的样本，并防止下溢 */
                samples_since_calc -= PPG_LIVE_CALC_STRIDE;
                if (samples_since_calc < 0) samples_since_calc = 0;
            }
            /* 结果够稳就提前收尾；不稳则按原时长兜底（手动模式没有时长上限） */
            bool early_done = false;
            if (page == PAGE_HR_SPO2) {
                uint32_t elapsed_ms_now = (uint32_t)(elapsed_ticks * portTICK_PERIOD_MS);
                if (Health_GetMeasTarget() == MEAS_TARGET_HR) {
                    early_done = g_health.hr_valid &&
                                 elapsed_ms_now >= MEAS_EARLY_HR_MS &&
                                 hist_recent_stable(hr_hist, hr_hist_count,
                                                    MEAS_EARLY_HR_N, MEAS_EARLY_HR_SPREAD);
                } else {
                    early_done = g_health.spo2_valid &&
                                 elapsed_ms_now >= MEAS_EARLY_SPO2_MS &&
                                 hist_recent_stable(spo2_hist, spo2_hist_count,
                                                    MEAS_EARLY_SPO2_N, MEAS_EARLY_SPO2_SPREAD);
                }
            }
            /* 手动测心率/血氧：一直测到按“停止”（不自动收尾）；
             * 只有自动检测才用提前收尾/时长兜底。 */
            if (!manual_cont && (early_done || elapsed_ticks >= pdMS_TO_TICKS(meas_duration_ms()))) {
                if (hr_hist_count > 0 || spo2_hist_count > 0 || bp_hist_count > 0 || bs_hist_count > 0) {
                    /* 优先使用多次实时结果的去极值均值 */
                    if (hr_hist_count > 0) {
                        int hr_avg = average_trim_int(hr_hist, hr_hist_count);
                        /* 历史里可能混有改上限之前的旧值，收尾时再卡一次 */
                        if (hr_avg > Health_GetHrMax()) hr_avg = Health_GetHrMax();
                        if (hr_avg < Health_GetHrMin()) hr_avg = Health_GetHrMin();
                        g_health.heart_rate = hr_avg;
                        g_health.hr_valid = true;
                    }
                    if (spo2_hist_count > 0) {
                        g_health.spo2 = average_trim_int(spo2_hist, spo2_hist_count);
                        g_health.spo2_valid = true;
                    }
                    if (bp_hist_count > 0) {
                        g_health.systolic_bp = average_trim_int(sbp_hist, bp_hist_count);
                        g_health.diastolic_bp = average_trim_int(dbp_hist, bp_hist_count);
                        g_health.bp_valid = true;
                    }
                    if (bs_hist_count > 0) {
                        g_health.blood_sugar = average_trim_float(bs_hist, bs_hist_count);
                        g_health.bs_valid = true;
                    }
                } else {
                    /* 兜底：历史为空时做一次即时计算，避免空白结果 */
                    Health_CalcHrSpo2();
                    if (page == PAGE_BP) Health_EstimateBP();
                    if (page == PAGE_BS) Health_EstimateBS();
                }
                /* 心率/血氧保留最后读数（同超时分支），只做上限保护 */
                if (g_health.spo2 > 100) g_health.spo2 = 100;
                if (page == PAGE_BP && !g_health.bp_valid) { g_health.systolic_bp = 0; g_health.diastolic_bp = 0; }
                if (page == PAGE_BS && !g_health.bs_valid) { g_health.blood_sugar = 0; }
                /* 到时结束：通知 UI、清进度、打日志、复位计时 */
                if (!auto_mode || !g_health.measuring) UI_SetMeasState(MEAS_DONE);
                if (auto_mode) g_health.auto_result = (g_health.heart_rate > 0 || g_health.spo2 > 0);
                g_health.measuring = false;
                g_health.auto_measuring = false;
                g_health.display_progress = 0;
                log_measurement_values(early_done ? "DONE(early)" : "DONE");
                Health_SaveLastVital();   /* 收尾把最后读数落 Flash */
                MAX30102_Shutdown();       /* 测完关灯省电 */
                meas_start_tick = 0;
                /* 测量结束提示：心率/血氧页出数时已响过一声，这里不再响；其他页两声 */
                meas_done_feedback(auto_mode, s_meas_beeped);
            }
        }
        /* 体温：与 PPG 不同，一次阻塞读数即可，不跑 FIFO 循环 */
        else if (page == PAGE_TEMP) {
            /* 体温页已标记完成则不再重复测温 */
            if (UI_GetMeasState() == MEAS_DONE) {
                /* 已置完成则本分支只休眠，直到用户离开页或 UI 重新发起 */
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            /* 用 elapsed 前 100ms 窗口触发一次测温，避免每圈都读 AHT20 */
            if (elapsed_ticks < pdMS_TO_TICKS(100)) {
                printf("\n[SENSOR] 开始体温测量...\n");
                Health_MeasureTemperature();  /* 读 AHT20，阻塞约 100ms */
                printf("\n[SENSOR] 体温测量完成\n");
                /* 测量完成 */
                UI_SetMeasState(MEAS_DONE);
                g_health.measuring = false;
                meas_start_tick = 0;  /* 重置，允许退出循环 */
                /* 体温同样接入统一预警检查 */
                Buzzer_CheckAlertFor(alert_scope_now());
            }
        }
        /* 任务主循环节流，防止空转占满 CPU */
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
/* 入口：外设、开机动画、sensor_task、主循环（触摸/按键/计步/UI） */
void LCD_DEMO(void)
{
    /* 外设/模块按依赖顺序初始化 */
    CST816_Init();
    LCD_Init();
    Button_Init();
    Buzzer_Init();
    Music_Init();
    Fall_Init();          /* 跌倒检测任务（自己等 MPU6050 就绪）+ 读 NVS 开关 */
    Alert_Init();
    Battery_Init(); 
    Health_Init();
    UI_Init();
    IOT_Cloud_Init();
    /* 天气：只读 NVS（缓存 + 经纬度），真正的 HTTP 请求在天气页/刷新时才起任务 */
    Weather_Init();

    /* 读 NVS 里上次的亮度（默认 70%）并打开背光，再显示启动页 */
    LCD_Backlight_Load();
    draw_boot_splash();
    vTaskDelay(pdMS_TO_TICKS(LOGO_DURATION));
    /* LVGL 移植层（显示缓冲、tick、输入设备） */
    lv_port_init();
    /* 启动后台采集任务，主线程仅负责交互与渲染 */
    /* 传感器 I2C 与核 0 上 LVGL/SPI 分离，减轻滑动时 CPU 争抢 */
    xTaskCreatePinnedToCore(sensor_task, "sensor", 4096, NULL, 5, NULL, 1);
    /* 步数已改为 NVS 持久化：Health_Init() 里恢复今日累计，这里不再清零 */
    /* 主循环：IMU 日志分频、计步轮询分频、触摸手势边沿记忆 */
    static uint32_t gyro_print_cnt = 0;
    static uint8_t step_poll_div = 0;
    /* CST816 GestureID 会保持到下次手势，每圈都读会重复切页；仅在寄存器变化沿响应一次 */
    static uint8_t s_last_cst816_gesture = NOGESTURE;
    /* 常驻循环：导航、测值、LVGL、计步/IMU、按键与滑动手势 */
    while (1) {
        /* ---------- 睡眠模式：只留按键唤醒，LVGL / 触摸 / 手势 / 计步全部停工 ---------- */
        /* 屏已经 Sleep In、射频已关、CPU 已降频并允许浅睡。
         * 这里 100ms 一拍只为轮询按键，其余时间让 esp_pm 把 CPU 送进 light sleep。 */
        if (PWR_SleepModeActive()) {
            ButtonEvent b = Button_GetEvent();
            if (b != BTN_NONE) {
                PWR_SleepModeExit();      /* 任意按键：退出睡眠模式并点亮屏幕 */
            }

            /* 每秒采一次加速度喂给深睡判定：MPU 内部跑 20Hz，读一次取当前重力方向就够。
             * 只有"睡眠页计时在跑"时 SLEEPSTAGE 才是 Active，否则连 I2C 都不读——
             * 本次只是普通待机，不需要产生睡眠数据。 */
            if (SLEEPSTAGE_IsActive()) {
                static TickType_t s_stage_tick = 0;
                TickType_t now_stage = xTaskGetTickCount();
                if (s_stage_tick == 0 || (now_stage - s_stage_tick) >= pdMS_TO_TICKS(1000)) {
                    s_stage_tick = now_stage;
                    int16_t ax = 0, ay = 0, az = 0;
                    MPU6050_ReadAccel(&ax, &ay, &az);
                    SLEEPSTAGE_Tick1s(ax, ay, az);
                }
            }

            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        /* 上一轮触摸里请求的切屏：在本轮任何 LVGL 活动之前执行，避免与 indev/事件重入 */
        UI_ProcessPendingNavigation();
        /* 先写 label 脏区，再 tick+handler，减少「刷新落后于数据」一帧 */
        UI_UpdateMeasurement();
        UI_DrawCurrentPage();

        /* LVGL 时间轴按真实经过时间推进。原来固定 +UI_LOOP_PERIOD_MS，
         * 渲染/SPI 让单圈变慢时 LVGL 定时器会整体慢于真实时间，
         * 睡眠页的 1s 定时器就会隔好几秒才触发，秒表看起来 1→3→7 乱跳。 */
        {
            static uint32_t s_lv_tick_ms = 0;
            uint32_t now_ms = (uint32_t)xTaskGetTickCount() * (uint32_t)portTICK_PERIOD_MS;
            uint32_t dt;
            if (s_lv_tick_ms == 0)
                dt = UI_LOOP_PERIOD_MS;
            else {
                dt = now_ms - s_lv_tick_ms;
                if (dt == 0) dt = 1;
                if (dt > 100) dt = 100;   /* 偶发长阻塞时限幅，避免一次跳太多 */
            }
            s_lv_tick_ms = now_ms;
            lv_tick_inc(dt);
        }
        lv_timer_handler();

        /* 计步：约每 40ms 读一次 I2C，降低与 SPI flush 抢时间 */
        if (++step_poll_div >= 10) {
            step_poll_div = 0;
            /* 跨天清零：不管 MPU 在不在都跑 */
            Health_StepsTick();
            if (MPU6050_IsReady()) {
                /* MPU 的计数器每次上电从 0 开始，这里只把“增量”加进今日累计，
                 * 掉电重启后接着之前的数往下走，不会从 0 重记 */
                static uint32_t s_mpu_steps_last = 0;
                static uint32_t s_step_logged = 0;
                uint32_t steps_now = MPU6050_GetSteps();
                if (steps_now >= s_mpu_steps_last) {
                    Health_StepsAddDelta(steps_now - s_mpu_steps_last);
                }
                s_mpu_steps_last = steps_now;   /* 计数器被复位时只重新对齐，不重复累加 */
                if (Health_GetStepsToday() != s_step_logged) {
                    s_step_logged = Health_GetStepsToday();
                    ESP_LOGI("STEP", "steps=%lu", (unsigned long)s_step_logged);
                }
                /* 抬腕亮屏：同一节拍顺带读一次加速度；只有“自动息屏”时才会因此点亮 */
                MPU6050_Data mpu_w;
                MPU6050_ReadAll(&mpu_w);
                lv_ui_raise_wake_check(mpu_w.ax, mpu_w.ay, mpu_w.az);
            }
        }
        /* 约 250×4ms≈1s 打一条 IMU 日志（未探测到 MPU6050 时不读，避免打印总线垃圾） */
        if (++gyro_print_cnt >= 250) {
            gyro_print_cnt = 0;
            if (MPU6050_IsReady()) {
                MPU6050_Data mpu;
                MPU6050_ReadAll(&mpu);
                ESP_LOGI("MPU6050", "ax=%d ay=%d az=%d gx=%d gy=%d gz=%d temp=%.2f step_count=%lu",
                         mpu.ax, mpu.ay, mpu.az,
                         mpu.gx, mpu.gy, mpu.gz,
                         (double)mpu.temp,
                         (unsigned long)Health_GetStepsToday());
            }
        }
        /* ---------- 物理按键（消抖在 Button 层） ---------- */
        /* 按键1：任意界面回主页；按键2：息屏/亮屏（背光关掉，计步与采集照常跑） */
        ButtonEvent btn = Button_GetEvent();
        if (btn == BTN_CONFIRM) {
            lv_ui_goto_home();
        } else if (btn == BTN_BACK) {
            lv_ui_toggle_display();
        } else if (btn == BTN_CONFIRM_LONG) {
            lv_ui_confirm_long_press();   /* 长按按键1：小电视里弹「是否退出小电视」 */
        } else if (btn == BTN_BACK_LONG) {
            lv_ui_prompt_sleep_mode();    /* 长按按键2：弹「是否进入睡眠模式」 */
        }
        /* ---------- 滑动切屏：CST816 手势寄存器驱动（点击仍走 LVGL indev） ---------- */
        /* 必须每圈（4ms）读一次：GestureID 靠轮询采样，降频会让滑动的响应最多晚 20ms，
         * 实测手感明显变慢（抬手瞬间的值还可能被漏掉）。这里省下的 ~8% CPU 不值得拿触摸换。
         * 想真正省掉这部分轮询，应该把 IO21 的 INT 接成中断，只在有触摸时读 —— 见后续计划。 */
        {
            /* 读手势寄存器，仅在变化沿处理，避免同一手势重复切屏 */
            uint8_t gesture = CST816_ReadReg(GestureID);
            if (gesture != s_last_cst816_gesture) {
                ESP_LOGI("TOUCHDBG", "gesture=0x%02X", (unsigned)gesture); /* 调试：手势变化 */
                s_last_cst816_gesture = gesture;
                /* 上下左右滑动交给 GUI Guider 适配层做切屏 */
                if (gesture == LEFTGLIDE || gesture == RIGHTGLIDE ||
                    gesture == UPGLIDE || gesture == DOWNGLIDE)
                    lv_ui_handle_gesture(gesture);
            }
        }

        /* 主循环节拍，与界面刷新周期一致 */
        vTaskDelay(pdMS_TO_TICKS(UI_LOOP_PERIOD_MS));
    }
}
