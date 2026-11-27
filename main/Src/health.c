/*
 *********************************************************************************************************
 * File: health.c
 * Desc: health data algorithms for HR, SpO2, BP, BS and temperature.
 *********************************************************************************************************
 */
#include "Inc/health.h"
#include "Inc/max30102.h"   /* MAX30101_USE_GREEN：决定心率走绿光还是红外 */
#include "Inc/aht20.h"       /* 体温/湿度传感器 */
#include "esp_log.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>      /* 步数跨天判断 */
#include "nvs.h"       /* 步数持久化 */
#include "freertos/FreeRTOS.h"   /* TickType_t / pdMS_TO_TICKS */
#include "freertos/task.h"       /* xTaskGetTickCount */

HealthData g_health;

static const char *TAG = "HEALTH";

#ifndef HEALTH_USE_SPO2_QUADRATIC
#define HEALTH_USE_SPO2_QUADRATIC  0
#endif

#if HEALTH_USE_SPO2_QUADRATIC
#define SPO2_QUAD_A  1.5958422f
#define SPO2_QUAD_B  (-34.6596622f)
#define SPO2_QUAD_C  112.6898759f
#endif

#define HEALTH_BODY_TEMP_MIN_C       5.0f
#define HEALTH_BODY_TEMP_MAX_C       45.0f

#define PPG_SAMPLE_RATE_HZ           100
#define RR_MIN_SAMPLES               40   /* about 150 BPM */
#define RR_MAX_SAMPLES               150  /* about 40 BPM */
#define HR_MIN_BPM                   40
#define HR_MAX_BPM                   150
#define HR_AUTOCORR_MIN_BPM          50
#define HR_AUTOCORR_MAX_BPM          110

/* 接触判定：贴皮肤时 IR 直流一般 3~20 万 counts（10mA、4096nA 量程），
 * 裸露在空气里只有几百到几千。原来 1000 太低，噪声除以小 DC 会被放大成“脉搏”。 */
/* 实测这台机器在皮肤上只有几千 counts（红/红外 10mA 约 3400~5000，绿光 7.2mA 约 3000），
 * 原来 12000/4000 太乐观，直接把有效数据判成"没贴皮肤"。按"环境光几百 ~ 贴皮几千"
 * 的实测区间重定：门槛取贴皮值的 1/3 左右，仍能挡住空气/桌面（几百）。
 * 若换了模块计数值本来就高，可以往上调回来。 */
#define PPG_MIN_CONTACT_DC_IR        1500.0f
#define PPG_MIN_CONTACT_DC_RED       600.0f
/* 真实脉搏的峰峰值一般占 DC 的 0.1%~5%，超过 10% 不可能是血容变化 */
#define PPG_MAX_IR_P2P_RATIO         0.10f
#define PPG_MIN_IR_AC_COUNTS         20.0f
#define PPG_MIN_IR_AC_RATIO          0.00015f
#define PPG_MIN_IR_P2P_RATIO         0.00080f
/* 绿光（MAX30101）心率通道阈值：绿光手腕 SNR 更高，AC/DC 占比通常比红外大。
 * 数值是经验初值，戴上测不到或乱跳时先调这两个。 */
#define PPG_MIN_CONTACT_DC_GREEN     ((float)s_contact_dc)   /* 运行时可调：佩戴灵敏度，网页下发 contact_dc，默认 2500 */
#define PPG_MAX_GREEN_AC_RATIO       0.15f     /* 绿光 CV 上限：>15% 是环境光闪烁（50Hz 灯光），不是脉搏（真实脉搏 CV<5%） */
/* 连续几次实时分析都判"没信号"才认定未佩戴（约 3 次 × 0.6s ≈ 2 秒，滤掉瞬态） */
#define NO_CONTACT_CONSECUTIVE       3
#define PPG_MIN_GREEN_AC_RATIO       0.0002f
/* 绿光心率可信度门槛：单靠绿光自相关容易锁到噪声/谐波（表现为突然跳到 150），
 * 所以要求分数更高、结果落在生理范围、并且和红外不矛盾。 */
#define PPG_GREEN_MIN_ACORR          0.55f   /* 0.70 太严，绿光 AC 只有 1%，分数上不去 */
#define PPG_GREEN_HR_MIN             s_hr_min   /* 运行时可调：心率测量下限，网页下发 hr_min，默认 50 */
#define PPG_GREEN_HR_MAX             s_hr_max   /* 运行时可调：心率上限，网页下发 hr_max，默认 130 */
#define PPG_GREEN_HR_AGREE_TOL       18   /* 与红外相差超过这个 → 认为有一个锁错了 */
/* 接触兜底：峰峰值低于 0.6% 的一律算“弱信号”，必须通过自相关周期检查才给结果。
 * 手腕真实脉搏大约 0.3%~3%（acorr 通常 0.6 以上，能过）；
 * 桌面反射光/环境光抖动的幅度可能到 0.3%~1%，但没有稳定周期（acorr≈0），过不了。
 * 如果戴上反而测不到（acorr 上不去），把它调回 0.003。 */
#define PPG_WEAK_PI                  0.0025f   /* 本机实测手腕 PI 只有 0.3~0.7%，原来的 0.6% 会把真实结果当弱信号清掉 */
#define PPG_WEAK_ACORR_MIN           0.45f
#define PPG_SMOOTH_HALF_WINDOW       2
#define PPG_PEAK_LIST_MAX            16
#define PPG_RATIO_LIST_MAX           12
#define PPG_RR_OUTLIER_TOL           0.30f
#define HR_MIN_RR_COUNT              2
/* 至少 3 拍（= 2 个完整 R 值以上）才给血氧：只用 2 拍时，桌上噪声凑出的
 * 两个 R 也能算出 85~97%，这是“空气里也有血氧”的主要来源之一。 */
/* 原来只要 3 个峰值比例就出数：1~2 个心跳就开始显示，噪声一大就 89→91→100 乱跳。
 * 提到 8 个（配合 4 秒窗口），结果稳定得多；同时比市面表"测得更快"的问题也缓解。 */
#define SPO2_MIN_RATIO_COUNT         4     /* 逐拍比值够 4 拍就出数（原来 8：本机峰检测只找到 4~7 个峰，永远凑不满 → 一直"测量中"） */
#define SPO2_MIN_WINDOW_SAMPLES      600   /* 必须满窗（6 秒 = 满缓冲）才出血氧：
                                            * 4 秒窗口时 R 偏大，血氧会从 89 慢慢往上爬 */
#define SPO2_MIN_RMS_SAMPLES         500   /* 逐拍不够时，窗口满 5 秒就用整窗 RMS 比值兜底（不依赖峰检测） */
#define SPO2_MIN_R                   0.20f
#define SPO2_MAX_R                   1.60f
#define SPO2_MIN_VALID               80
#define SPO2_MAX_VALID               100

#define HR_SMOOTH_ALPHA              ((float)s_hr_smooth / 100.0f)   /* 运行时可调：网页下发 hr_smooth(70~95)，默认 88 */
#define SPO2_SMOOTH_ALPHA            0.80f
#define BP_SMOOTH_ALPHA              0.70f

#ifndef HEALTH_DEBUG_LOG
#define HEALTH_DEBUG_LOG             1
#endif

static uint32_t s_steps_today = 0;

/* ---- 步数持久化 ----
 * MPU6050 的步数计数器每次上电都从 0 开始，所以这里存的是“今日累计”，
 * 每次只把 MPU 的增量加进来；每 100 步（或 5 分钟）落一次 NVS，别按步写 flash。 */
#define STEPS_NS          "steps"
#define HEALTH_NS         "health"   /* 心率平滑等健康显示参数 */
#define HR_SMOOTH_KEY      "hrsmooth"
#define CONTACT_DC_KEY     "contactdc"
#define HR_MAX_KEY         "hrmax"
#define HR_MIN_KEY         "hrmin"
#define LAST_VITAL_KEY     "lastvital"   /* 最后有效心率/血氧 + 时间（blob） */
#define STEPS_KEY_TOTAL   "total"
#define STEPS_KEY_DATE    "date"      /* YYYYMMDD */
#define STEPS_SAVE_STEP   100u
#define STEPS_SAVE_SEC    300u

static uint32_t s_steps_saved = 0;        /* 已落盘的值 */
static uint32_t s_steps_date = 0;         /* 当前日期（0=还没校时） */
static uint32_t s_steps_file_date = 0;    /* NVS 里那条记录的日期 */
static TickType_t s_steps_save_tick = 0;

/* ---- 逐日步数历史 ----
 * 原来的实现跨天直接把 s_steps_today 清 0，前一天的数字就永久没了。
 * 这里在清零之前把 (日期, 步数) 压进一个 8 条的环，并作为 blob 写进同一个 NVS 命名空间。
 * 环形按日期从新到旧排列，index 0 是最新的一天。 */
#define STEPS_KEY_HIST  "hist"
static StepsDayRecord s_steps_hist[STEPS_HISTORY_MAX];
static int            s_steps_hist_n = 0;   /* 有效条数 0~8 */

static void steps_hist_save(void)
{
    nvs_handle_t h;
    if (nvs_open(STEPS_NS, NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_blob(h, STEPS_KEY_HIST, s_steps_hist,
                 sizeof(StepsDayRecord) * (size_t)s_steps_hist_n);
    nvs_commit(h);
    nvs_close(h);
}

static void steps_hist_load(void)
{
    memset(s_steps_hist, 0, sizeof(s_steps_hist));
    s_steps_hist_n = 0;

    nvs_handle_t h;
    if (nvs_open(STEPS_NS, NVS_READONLY, &h) != ESP_OK)
        return;

    size_t len = 0;
    if (nvs_get_blob(h, STEPS_KEY_HIST, NULL, &len) == ESP_OK && len > 0) {
        if (len > sizeof(s_steps_hist))
            len = sizeof(s_steps_hist);
        if (nvs_get_blob(h, STEPS_KEY_HIST, s_steps_hist, &len) == ESP_OK) {
            s_steps_hist_n = (int)(len / sizeof(StepsDayRecord));
            if (s_steps_hist_n > STEPS_HISTORY_MAX)
                s_steps_hist_n = STEPS_HISTORY_MAX;
        }
    }
    nvs_close(h);
}

/* 把某一天的步数记进历史；同一天重复调用只覆盖，不重复占位 */
static void steps_hist_push(uint32_t date, uint32_t steps)
{
    if (date == 0)
        return;

    for (int i = 0; i < s_steps_hist_n; i++) {
        if (s_steps_hist[i].date == date) {
            if (s_steps_hist[i].steps == steps)
                return;                 /* 没变化，不写 flash */
            s_steps_hist[i].steps = steps;
            steps_hist_save();
            return;
        }
    }

    int n = (s_steps_hist_n < STEPS_HISTORY_MAX) ? s_steps_hist_n : (STEPS_HISTORY_MAX - 1);
    for (int i = n; i > 0; i--)
        s_steps_hist[i] = s_steps_hist[i - 1];
    s_steps_hist[0].date  = date;
    s_steps_hist[0].steps = steps;
    if (s_steps_hist_n < STEPS_HISTORY_MAX)
        s_steps_hist_n++;

    steps_hist_save();
}

int Health_GetStepsHistory(StepsDayRecord *out, int max)
{
    if (out == NULL || max <= 0)
        return 0;
    int n = (s_steps_hist_n < max) ? s_steps_hist_n : max;
    for (int i = 0; i < n; i++)
        out[i] = s_steps_hist[i];
    return n;
}

static uint32_t ir_buf[PPG_BUF_SIZE];
static uint32_t red_buf[PPG_BUF_SIZE];
static uint32_t green_buf[PPG_BUF_SIZE];
static int ppg_idx = 0;
static int ppg_count = 0;

static uint32_t ir_linear[PPG_BUF_SIZE];
static uint32_t red_linear[PPG_BUF_SIZE];
static uint32_t green_linear[PPG_BUF_SIZE];
static float ir_norm[PPG_BUF_SIZE];
static float red_norm[PPG_BUF_SIZE];
#if MAX30101_USE_GREEN
static float green_norm[PPG_BUF_SIZE];
#endif
static float ir_smooth[PPG_BUF_SIZE];
static float red_smooth[PPG_BUF_SIZE];
#if MAX30101_USE_GREEN
static float green_smooth[PPG_BUF_SIZE];
#endif

static int s_hr_smoothed = 0;
static bool s_hr_smoothed_valid = false;
static int s_spo2_smoothed = 0;
static bool s_spo2_smoothed_valid = false;
static int s_live_hr_miss_count = 0;
static int s_live_spo2_miss_count = 0;
/* 大跳变保护：偶发漏拍会让 RR 变成 2 倍、心率瞬间掉一半。
 * 新值偏离当前显示超过 20%（至少 8bpm）时，要连续两帧一致才接受。 */
static int s_hr_jump_cand = 0;
static int s_hr_jump_cnt = 0;
static int s_spo2_jump_cand = 0;
static int s_spo2_jump_cnt = 0;
static int s_no_contact_cnt = 0;   /* 连续几次分析都判"没信号"：未佩戴/未贴紧 */
static int s_hr_smooth = 88;         /* 心率显示平滑强度 70~95，网页可调（默认 88 = alpha 0.88） */
static int s_contact_dc = 2500;       /* 佩戴灵敏度：绿光 DC 门槛 1000~4000 */
static int s_hr_max = 130;            /* 心率测量上限 100~180 BPM */
static int s_hr_min = 50;             /* 心率测量下限 30~100 BPM */
static int s_sbp_smoothed = 0;
static int s_dbp_smoothed = 0;
static bool s_bp_smoothed_valid = false;

/* 中值环：先取最近 N 次的中位数（单帧离群直接丢掉），再做 EMA。
 *
 * ⚠️ 环越深越稳，但显示越滞后：中位数对应的是"中间那一帧"，
 * 5 帧 × 0.4s → 显示值比真实值晚约 0.8s；3 帧 → 约 0.4s。
 * 心率对实时性敏感（用户会拿手指/另一块表对照），所以用 3；
 * 血氧变化本来就慢，用 5 换稳定性。
 * 注意：环没填满时用已有数量的中位数，**早期样本不会被丢弃**。 */
#define HR_MED_RING     3   /* 心率：3 帧（约 0.8s 窗口），显示延迟 ≈ 0.4s */
#define SPO2_MED_RING   5   /* 血氧：5 帧（约 2s 窗口），更稳 */
#define MED_RING_MAX    8   /* 排序临时数组上限（≥ 上面两个深度） */
static int s_hr_raw[HR_MED_RING];
static int s_hr_raw_n = 0;
static int s_hr_raw_pos = 0;
static int s_spo2_raw[SPO2_MED_RING];
static int s_spo2_raw_n = 0;
static int s_spo2_raw_pos = 0;

/* ---- 血氧首次出数的闸门 ----
 * 血氧窗口没填满时 R 偏大 → 血氧偏低，表现为 89→90→91 一路往上爬，
 * 最后才稳定到真值。所以第一次出数要等：① 缓冲写满（6 秒）
 * ② 连续两帧接近，再一次性亮出稳定值，中间爬升过程不显示。 */
#define SPO2_SEED_N     2
#define SPO2_SEED_TOL   3
static int s_spo2_seed[SPO2_SEED_N];
static int s_spo2_seed_n = 0;

static void spo2_seed_push(int v)
{
    if (s_spo2_seed_n < SPO2_SEED_N) {
        s_spo2_seed[s_spo2_seed_n++] = v;
    } else {
        for (int i = 1; i < SPO2_SEED_N; i++)
            s_spo2_seed[i - 1] = s_spo2_seed[i];
        s_spo2_seed[SPO2_SEED_N - 1] = v;
    }
}

static bool spo2_seed_ready(void)
{
    if (s_spo2_seed_n < SPO2_SEED_N)
        return false;
    int diff = s_spo2_seed[0] - s_spo2_seed[1];
    if (diff < 0)
        diff = -diff;
    return diff <= SPO2_SEED_TOL;
}

static void spo2_seed_reset(void)
{
    s_spo2_seed_n = 0;
}

#define LIVE_RESULT_HOLD_FRAMES  30   /* 连续 30 帧（0.4s/帧 ≈ 12s）没新结果 → 只标"本次无效"，读数保留不动 */

typedef enum {
    PPG_FAIL_NONE = 0,
    PPG_FAIL_NOT_ENOUGH_SAMPLES,
    PPG_FAIL_LOW_DC,
    PPG_FAIL_LOW_AC,
    PPG_FAIL_UNSTABLE,
    PPG_FAIL_WEAK_SIGNAL,
    PPG_FAIL_NO_PEAKS,
    PPG_FAIL_BAD_RATIO,
} PpgFailReason;

typedef struct {
    int sample_count;
    float dc_red;
    float dc_ir;
    float ac_red;
    float ac_ir;
    float dc_green;   /* 绿光直流（仅 MAX30101，诊断用） */
    float ac_green;   /* 绿光交流 */
    float green_p2p;  /* 绿光峰峰值占比（诊断：脉搏强不强） */
    float ir_rms_ratio;
    float ir_p2p_ratio;
    float peak_threshold;
    float peak_prominence;
    int peak_count;
    int rr_count;
    float rr_median;
    float acorr_lag;
    float acorr_score;
    int ratio_count;
    float ratio_median;
    bool ratio_rms;   /* 本次 R 来自整窗 RMS 兜底（不是逐拍法），日志标 (rms) */
    int hr;
    int hr_green;   /* 绿光自相关算出的候选心率（诊断用，未通过校验时不出现在 hr 里） */
    int spo2;
    bool hr_valid;
    bool spo2_valid;
    PpgFailReason reason;
} PpgAnalysis;

static const char *ppg_reason_str(PpgFailReason reason)
{
    switch (reason) {
    case PPG_FAIL_NONE:
        return "ok";
    case PPG_FAIL_NOT_ENOUGH_SAMPLES:
        return "need_more_samples";
    case PPG_FAIL_LOW_DC:
        return "dc_too_low";
    case PPG_FAIL_LOW_AC:
        return "ppg_too_flat";
    case PPG_FAIL_UNSTABLE:
        return "signal_unstable";
    case PPG_FAIL_WEAK_SIGNAL:
        return "weak_signal";
    case PPG_FAIL_NO_PEAKS:
        return "peak_not_enough";
    case PPG_FAIL_BAD_RATIO:
        return "ratio_invalid";
    default:
        return "unknown";
    }
}

static void log_ppg_analysis(const char *stage, const PpgAnalysis *analysis)
{
#if HEALTH_DEBUG_LOG
    ESP_LOGI(TAG,
             "%s n=%d dcIR=%.0f dcRED=%.0f dcGRN=%.0f acIR=%.1f(%.3f%%) acGRN=%.1f gP2P=%.2f%% p2p=%.3f%% peaks=%d rr=%d acorr=%.1f/%.2f Rbeats=%d%s R=%.3f hr=%d gHR=%d spo2=%d reason=%s",
             stage,
             analysis->sample_count,
             analysis->dc_ir,
             analysis->dc_red,
             analysis->dc_green,
             analysis->ac_ir,
             analysis->ir_rms_ratio * 100.0f,
             analysis->ac_green,
             analysis->green_p2p * 100.0f,
             analysis->ir_p2p_ratio * 100.0f,
             analysis->peak_count,
             analysis->rr_count,
             analysis->acorr_lag,
             analysis->acorr_score,
             analysis->ratio_count,
             analysis->ratio_rms ? "(rms)" : "",
             analysis->ratio_median,
             analysis->hr,
             analysis->hr_green,
             analysis->spo2,
             ppg_reason_str(analysis->reason));
#else
    (void)stage;
    (void)analysis;
#endif
}

/* 今天的日期 YYYYMMDD；没校时返回 0 */
static uint32_t steps_today_date(void)
{
    time_t now = time(NULL);
    if (now < 1700000000) {
        return 0;
    }
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    return (uint32_t)(tm_now.tm_year + 1900) * 10000u +
           (uint32_t)(tm_now.tm_mon + 1) * 100u +
           (uint32_t)tm_now.tm_mday;
}

static void steps_save_to_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open(STEPS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u32(h, STEPS_KEY_TOTAL, s_steps_today);
    nvs_set_u32(h, STEPS_KEY_DATE, s_steps_date);
    nvs_commit(h);
    nvs_close(h);

    s_steps_saved = s_steps_today;
    s_steps_file_date = s_steps_date;
    s_steps_save_tick = xTaskGetTickCount();
}

/* 开机从 NVS 恢复；日期不是今天就清零 */
static void steps_load_from_nvs(void)
{
    s_steps_today = 0;
    s_steps_saved = 0;
    s_steps_date = steps_today_date();
    s_steps_file_date = 0;

    steps_hist_load();          /* 先恢复逐日历史，后面清零时要往里补一条 */

    nvs_handle_t h;
    if (nvs_open(STEPS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint32_t total = 0;
        uint32_t date = 0;
        if (nvs_get_u32(h, STEPS_KEY_TOTAL, &total) == ESP_OK) {
            s_steps_today = total;
        }
        if (nvs_get_u32(h, STEPS_KEY_DATE, &date) == ESP_OK) {
            s_steps_file_date = date;
        }
        nvs_close(h);
    }

    /* 已经校时且记录不是今天：先把那天的值补进历史，再把今日清零 */
    if (s_steps_date != 0 && s_steps_file_date != 0 && s_steps_date != s_steps_file_date) {
        steps_hist_push(s_steps_file_date, s_steps_today);
        s_steps_today = 0;
    }

    s_steps_saved = s_steps_today;
    s_steps_save_tick = xTaskGetTickCount();
    ESP_LOGI(TAG, "步数恢复 %lu（记录日期 %lu，今天 %lu）",
             (unsigned long)s_steps_today, (unsigned long)s_steps_file_date,
             (unsigned long)s_steps_date);
}

/* 跨天/刚校时的日期对齐 */
static void steps_refresh_date(void)
{
    uint32_t d = steps_today_date();
    if (d == 0) {
        return;                       /* 还没校时，先不动 */
    }

    if (s_steps_date == 0) {          /* 刚校时：和 NVS 里的日期比一次 */
        s_steps_date = d;
        if (s_steps_file_date != 0 && d != s_steps_file_date) {
            /* 先把 NVS 里那天的值补进历史，再清零 */
            steps_hist_push(s_steps_file_date, s_steps_today);
            s_steps_today = 0;        /* 存的是昨天/更早的 */
            ESP_LOGI(TAG, "步数记录日期 %lu 不是今天 %lu，归档后清零",
                     (unsigned long)s_steps_file_date, (unsigned long)d);
        }
        s_steps_saved = s_steps_today;
        steps_save_to_nvs();
        return;
    }

    if (d != s_steps_date) {          /* 跨天 */
        steps_hist_push(s_steps_date, s_steps_today);   /* 把昨天这天的值存进历史 */
        s_steps_date = d;
        s_steps_today = 0;
        s_steps_saved = 0;
        ESP_LOGI(TAG, "跨天，步数归档并清零（%lu）", (unsigned long)d);
        steps_save_to_nvs();
    }
}

void Health_StepsTick(void)
{
    steps_refresh_date();
}

void Health_StepsAddDelta(uint32_t delta)
{
    if (delta == 0) {
        return;
    }

    steps_refresh_date();
    s_steps_today += delta;

    if (s_steps_today < delta) {      /* 溢出保护，基本不会发生 */
        s_steps_today = delta;
    }

    bool by_step = (s_steps_today - s_steps_saved) >= STEPS_SAVE_STEP;
    bool by_time = (xTaskGetTickCount() - s_steps_save_tick) >= pdMS_TO_TICKS(STEPS_SAVE_SEC * 1000u);
    if (by_step || by_time) {
        steps_save_to_nvs();
    }
}

uint32_t Health_GetStepsToday(void)
{
    return s_steps_today;
}

void Health_SetStepsToday(uint32_t steps)
{
    s_steps_today = steps;
}

int Health_GetPpgCount(void)
{
    return ppg_count;
}

int Health_GetDisplayProgress(void)
{
    return g_health.display_progress;
}

/* 未佩戴/未贴紧：连续 NO_CONTACT_CONSECUTIVE 次分析都判"没信号"（dc 太低/脉搏太弱）
 * 就认为没戴表。供 lcd_demo 在手动测心率/血氧时弹窗提醒。 */
bool Health_IsNoContact(void)
{
    return s_no_contact_cnt >= NO_CONTACT_CONSECUTIVE;
}

/* 清空最后的心率/血氧值：点"开始"重新测时调，让屏幕回到 -- */
void Health_ClearResults(void)
{
    g_health.heart_rate = 0;
    g_health.spo2 = 0;
    g_health.hr_valid = false;
    g_health.spo2_valid = false;
    g_health.heart_rate_time = 0;
    g_health.spo2_time = 0;
    g_health.meas_hr_seen = false;
    g_health.meas_spo2_seen = false;
    s_hr_smoothed_valid = false;
    s_spo2_smoothed_valid = false;
    spo2_seed_reset();
    s_hr_raw_n = 0;
    s_hr_raw_pos = 0;
    s_spo2_raw_n = 0;
    s_spo2_raw_pos = 0;
}

/* 把最后有效心率/血氧 + 时间写 NVS。值没变就跳过，避免反复擦写 flash。 */
void Health_SaveLastVital(void)
{
    static uint32_t s_saved[4];
    uint32_t cur[4] = {
        (uint32_t)g_health.heart_rate,
        (uint32_t)g_health.spo2,
        g_health.heart_rate_time,
        g_health.spo2_time
    };
    if (memcmp(cur, s_saved, sizeof(cur)) == 0)
        return;                       /* 没变，不写 */
    memcpy(s_saved, cur, sizeof(cur));

    nvs_handle_t h;
    if (nvs_open(HEALTH_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, LAST_VITAL_KEY, cur, sizeof(cur));
        nvs_commit(h);
        nvs_close(h);
    }
}

/* 心率显示平滑强度：70~95 对应 alpha 0.70~0.95，值越大数值变化越慢。
 * 网页下发 hr_smooth 走这里，改完写 NVS，重启保留。 */
void Health_SetHrSmooth(int v)
{
    if (v < 70) v = 70;
    if (v > 95) v = 95;
    if (s_hr_smooth == v)
        return;
    s_hr_smooth = v;

    nvs_handle_t h;
    if (nvs_open(HEALTH_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, HR_SMOOTH_KEY, (uint8_t)v);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI("HEALTH", "心率平滑强度：%d（alpha=%.2f）", v, (double)(v / 100.0f));
}

int Health_GetHrSmooth(void)
{
    return s_hr_smooth;
}

/* 佩戴灵敏度：绿光 DC 门槛。值越小越容易判"戴上"（戴得松也能测），
 * 值越大越严格（放桌上/环境光更容易被挡掉）。 */
void Health_SetContactDc(int v)
{
    if (v < 1000) v = 1000;
    if (v > 4000) v = 4000;
    if (s_contact_dc == v)
        return;
    s_contact_dc = v;

    nvs_handle_t h;
    if (nvs_open(HEALTH_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u16(h, CONTACT_DC_KEY, (uint16_t)v);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI("HEALTH", "佩戴灵敏度：%d", v);
}

int Health_GetContactDc(void)
{
    return s_contact_dc;
}

/* 心率上限：峰值/自相关算出的心率超过它就丢弃（防假高值）。 */
void Health_SetHrMax(int v)
{
    if (v < 100) v = 100;
    if (v > 180) v = 180;
    if (s_hr_max == v)
        return;
    s_hr_max = v;

    /* 保证上限 > 下限 */
    if (s_hr_max <= s_hr_min + 5) {
        s_hr_min = s_hr_max - 10;
        if (s_hr_min < 30) s_hr_min = 30;
    }

    nvs_handle_t h;
    if (nvs_open(HEALTH_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, HR_MAX_KEY, (uint8_t)s_hr_max);
        nvs_set_u8(h, HR_MIN_KEY, (uint8_t)s_hr_min);   /* 可能被连带调整 */
        nvs_commit(h);
        nvs_close(h);
    }
    /* 上限变了：清掉心率的平滑/中值残留。
     * 否则改上限前测到的 15x 会按平滑系数慢慢衰减（0.79 时能看到 156→150→…），
     * 明明上限已经 125，界面上还会蹦出越界值。 */
    s_hr_smoothed_valid = false;
    s_hr_raw_n = 0;
    s_hr_raw_pos = 0;
    s_hr_jump_cand = 0;
    s_hr_jump_cnt = 0;
    /* 当前读数已经落在新范围外（改上限前测到的 15x）：直接清掉，
     * 屏幕上显示 "--"，别让一个越界值继续挂着冒充新结果。 */
    if (g_health.heart_rate < s_hr_min || g_health.heart_rate > s_hr_max) {
        g_health.heart_rate = 0;
        g_health.heart_rate_time = 0;
        g_health.hr_valid = false;
        g_health.meas_hr_seen = false;
    }
    ESP_LOGI("HEALTH", "心率测量上限：%d（下限 %d）", s_hr_max, s_hr_min);
}

int Health_GetHrMax(void)
{
    return s_hr_max;
}

/* 心率测量下限：峰值/自相关算出的心率低于它就丢弃。
 * 主要防"漏一拍算成一半"（比如真实 96 被算成 48）；设太高会把偏慢的真实心率也拒掉。 */
void Health_SetHrMin(int v)
{
    if (v < 30) v = 30;
    if (v > 100) v = 100;
    if (s_hr_min == v)
        return;
    s_hr_min = v;

    /* 保证下限 < 上限：两者只差不够就一起调整，避免出现空区间 */
    if (s_hr_min >= s_hr_max - 5) {
        s_hr_max = s_hr_min + 10;
        if (s_hr_max > 180) s_hr_max = 180;
    }

    nvs_handle_t h;
    if (nvs_open(HEALTH_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, HR_MIN_KEY, (uint8_t)s_hr_min);
        nvs_set_u8(h, HR_MAX_KEY, (uint8_t)s_hr_max);   /* 可能被连带调整 */
        nvs_commit(h);
        nvs_close(h);
    }
    /* 下限变了同样清残留，避免旧值衰减期间落在范围外 */
    s_hr_smoothed_valid = false;
    s_hr_raw_n = 0;
    s_hr_raw_pos = 0;
    s_hr_jump_cand = 0;
    s_hr_jump_cnt = 0;
    /* 当前读数已经落在新范围外（改上限前测到的 15x）：直接清掉，
     * 屏幕上显示 "--"，别让一个越界值继续挂着冒充新结果。 */
    if (g_health.heart_rate < s_hr_min || g_health.heart_rate > s_hr_max) {
        g_health.heart_rate = 0;
        g_health.heart_rate_time = 0;
        g_health.hr_valid = false;
        g_health.meas_hr_seen = false;
    }
    ESP_LOGI("HEALTH", "心率测量下限：%d（上限 %d）", s_hr_min, s_hr_max);
}

int Health_GetHrMin(void)
{
    return s_hr_min;
}

static void copy_ring_to_linear(const uint32_t *ring_red, const uint32_t *ring_ir, const uint32_t *ring_green,
                                uint32_t *out_red, uint32_t *out_ir, uint32_t *out_green,
                                int count, int write_idx)
{
    int start = (count == PPG_BUF_SIZE) ? write_idx : 0;
    for (int i = 0; i < count; i++) {
        int pos = (start + i) % PPG_BUF_SIZE;
        out_red[i] = ring_red[pos];
        out_ir[i] = ring_ir[pos];
        out_green[i] = ring_green[pos];
    }
}

static float calc_dc(const uint32_t *buf, int count)
{
    float sum = 0.0f;
    for (int i = 0; i < count; i++) {
        sum += (float)buf[i];
    }
    return (count > 0) ? (sum / (float)count) : 0.0f;
}

static float calc_ac(const uint32_t *buf, int count, float dc)
{
    float sum_sq = 0.0f;
    for (int i = 0; i < count; i++) {
        float diff = (float)buf[i] - dc;
        sum_sq += diff * diff;
    }
    return (count > 0) ? sqrtf(sum_sq / (float)count) : 0.0f;
}

static void normalize_signal(const uint32_t *src, float *dst, int count, float dc)
{
    if (dc < 1.0f) {
        memset(dst, 0, sizeof(float) * (size_t)count);
        return;
    }
    for (int i = 0; i < count; i++) {
        dst[i] = ((float)src[i] - dc) / dc;
    }
}

static void moving_average_centered(const float *src, float *dst, int count, int half_window)
{
    for (int i = 0; i < count; i++) {
        int begin = i - half_window;
        int end = i + half_window;
        if (begin < 0) begin = 0;
        if (end >= count) end = count - 1;

        float sum = 0.0f;
        int n = 0;
        for (int j = begin; j <= end; j++) {
            sum += src[j];
            n++;
        }
        dst[i] = (n > 0) ? (sum / (float)n) : 0.0f;
    }
}

static void calc_mean_std_float(const float *buf, int count, float *mean_out, float *std_out)
{
    float mean = 0.0f;
    for (int i = 0; i < count; i++) {
        mean += buf[i];
    }
    mean = (count > 0) ? (mean / (float)count) : 0.0f;

    float sum_sq = 0.0f;
    for (int i = 0; i < count; i++) {
        float diff = buf[i] - mean;
        sum_sq += diff * diff;
    }

    if (mean_out) *mean_out = mean;
    if (std_out) *std_out = (count > 0) ? sqrtf(sum_sq / (float)count) : 0.0f;
}

static float median_int_values(const int *src, int count)
{
    if (count <= 0) {
        return 0.0f;
    }

    int tmp[PPG_PEAK_LIST_MAX];
    if (count > PPG_PEAK_LIST_MAX) {
        count = PPG_PEAK_LIST_MAX;
    }
    for (int i = 0; i < count; i++) {
        tmp[i] = src[i];
    }

    for (int i = 1; i < count; i++) {
        int v = tmp[i];
        int j = i;
        while (j > 0 && tmp[j - 1] > v) {
            tmp[j] = tmp[j - 1];
            j--;
        }
        tmp[j] = v;
    }

    int mid = count / 2;
    if ((count & 1) != 0) {
        return (float)tmp[mid];
    }
    return ((float)tmp[mid - 1] + (float)tmp[mid]) * 0.5f;
}

static float median_float_values(const float *src, int count)
{
    if (count <= 0) {
        return 0.0f;
    }

    float tmp[PPG_RATIO_LIST_MAX];
    if (count > PPG_RATIO_LIST_MAX) {
        count = PPG_RATIO_LIST_MAX;
    }
    for (int i = 0; i < count; i++) {
        tmp[i] = src[i];
    }

    for (int i = 1; i < count; i++) {
        float v = tmp[i];
        int j = i;
        while (j > 0 && tmp[j - 1] > v) {
            tmp[j] = tmp[j - 1];
            j--;
        }
        tmp[j] = v;
    }

    int mid = count / 2;
    if ((count & 1) != 0) {
        return tmp[mid];
    }
    return (tmp[mid - 1] + tmp[mid]) * 0.5f;
}

static int find_min_index(const float *buf, int begin, int end)
{
    if (begin > end) {
        return -1;
    }

    int min_index = begin;
    float min_value = buf[begin];
    for (int i = begin + 1; i <= end; i++) {
        if (buf[i] < min_value) {
            min_value = buf[i];
            min_index = i;
        }
    }
    return min_index;
}

static float interpolate_raw(uint32_t y0, uint32_t y1, int x0, int x1, int x)
{
    if (x1 <= x0) {
        return (float)y0;
    }

    float ratio = (float)(x - x0) / (float)(x1 - x0);
    return (float)y0 + ((float)y1 - (float)y0) * ratio;
}

static bool estimate_hr_autocorr(const float *signal, int count, float *lag_out, float *score_out)
{
    float energy0 = 0.0f;
    for (int i = 0; i < count; i++) {
        energy0 += signal[i] * signal[i];
    }
    if (energy0 <= 1e-9f) {
        return false;
    }

    float best_score = -1.0f;
    int best_lag = 0;

    for (int lag = RR_MIN_SAMPLES; lag <= RR_MAX_SAMPLES && lag < count - 8; lag++) {
        float dot = 0.0f;
        float energy_lag = 0.0f;
        int n = count - lag;
        for (int i = 0; i < n; i++) {
            dot += signal[i] * signal[i + lag];
            energy_lag += signal[i + lag] * signal[i + lag];
        }
        if (energy_lag <= 1e-9f) {
            continue;
        }

        float score = dot / sqrtf(energy0 * energy_lag);
        if (score > best_score) {
            best_score = score;
            best_lag = lag;
        }
    }

    if (best_lag <= 0 || best_score < 0.55f) {
        return false;
    }

    if (lag_out) *lag_out = (float)best_lag;
    if (score_out) *score_out = best_score;
    return true;
}

static int detect_peaks(const float *signal, int count, float threshold, float prominence_min, int *peaks, int max_peaks)
{
    int peak_count = 0;

    for (int i = 2; i < count - 2; i++) {
        if (!(signal[i] > signal[i - 1] && signal[i] >= signal[i + 1])) {
            continue;
        }
        if (signal[i] < threshold) {
            continue;
        }

        int left = i - RR_MAX_SAMPLES / 2;
        int right = i + RR_MAX_SAMPLES / 2;
        if (left < 0) left = 0;
        if (right >= count) right = count - 1;

        float left_min = signal[i];
        float right_min = signal[i];
        for (int j = left; j <= i; j++) {
            if (signal[j] < left_min) {
                left_min = signal[j];
            }
        }
        for (int j = i; j <= right; j++) {
            if (signal[j] < right_min) {
                right_min = signal[j];
            }
        }

        float prominence = signal[i] - fmaxf(left_min, right_min);
        if (prominence < prominence_min) {
            continue;
        }

        if (peak_count > 0 && i - peaks[peak_count - 1] < RR_MIN_SAMPLES) {
            if (signal[i] > signal[peaks[peak_count - 1]]) {
                peaks[peak_count - 1] = i;
            }
            continue;
        }

        if (peak_count < max_peaks) {
            peaks[peak_count++] = i;
        }
    }

    return peak_count;
}

/* 峰高过滤：重搏波、噪声小尖峰通常明显矮于主峰，按中位峰高砍掉。
 * 日志里 hr 在 50/133 之间跳，就是重搏波被当成第二个峰、或漏检一拍造成的。 */
static int filter_peaks_by_height(const float *signal, int *peaks, int count)
{
    if (count < 3) {
        return count;
    }

    float amps[PPG_PEAK_LIST_MAX];
    for (int i = 0; i < count; i++) {
        amps[i] = signal[peaks[i]];
    }

    float tmp[PPG_PEAK_LIST_MAX];
    for (int i = 0; i < count; i++) {
        tmp[i] = amps[i];
    }
    for (int i = 1; i < count; i++) {
        float v = tmp[i];
        int j = i - 1;
        while (j >= 0 && tmp[j] > v) {
            tmp[j + 1] = tmp[j];
            j--;
        }
        tmp[j + 1] = v;
    }
    float med = tmp[count / 2];
    if (med <= 1e-9f) {
        return count;              /* 基线漂得厉害时峰高可能为负，宁可不筛 */
    }

    int out = 0;
    for (int i = 0; i < count; i++) {
        if (amps[i] >= med * 0.40f) {
            peaks[out++] = peaks[i];
        }
    }
    return (out >= 2) ? out : count;
}

static void analyze_ppg_window(PpgAnalysis *analysis)
{
    memset(analysis, 0, sizeof(*analysis));
    analysis->sample_count = ppg_count;
    analysis->reason = PPG_FAIL_NOT_ENOUGH_SAMPLES;

    if (ppg_count < PPG_MIN_ANALYSIS_SAMPLES) {
        return;
    }

    copy_ring_to_linear(red_buf, ir_buf, green_buf, red_linear, ir_linear, green_linear, ppg_count, ppg_idx);

    analysis->dc_red = calc_dc(red_linear, ppg_count);
    analysis->dc_ir = calc_dc(ir_linear, ppg_count);
    analysis->ac_red = calc_ac(red_linear, ppg_count, analysis->dc_red);
    analysis->ac_ir = calc_ac(ir_linear, ppg_count, analysis->dc_ir);
    analysis->dc_green = calc_dc(green_linear, ppg_count);   /* 绿光诊断：0 说明绿光通道没数据 */
    analysis->ac_green = calc_ac(green_linear, ppg_count, analysis->dc_green);

#if MAX30101_USE_GREEN
    /* ---------- 心率模式：只点绿光，不跑红外/血氧 ----------
     * 驱动层在心率测量时把红/红外 LED 关掉了（省电、也避免红光干扰视觉），
     * 此时红外通道是 0。若继续走下面的红外峰值检测，会被"除以接近 0 的 DC"
     * 放大成噪声，算出离谱心率。所以心率单独一条路径。 */
    if (Health_GetMeasTarget() == MEAS_TARGET_HR) {
        if (analysis->dc_green < PPG_MIN_CONTACT_DC_GREEN) {
            analysis->reason = PPG_FAIL_LOW_DC;      /* 没贴皮肤（放桌上/空气，dc 太低） */
            return;
        }
        float g_ac_ratio = analysis->ac_green / analysis->dc_green;
        if (analysis->dc_green <= 1.0f || g_ac_ratio < PPG_MIN_GREEN_AC_RATIO) {
            analysis->reason = PPG_FAIL_LOW_AC;      /* 贴了但脉搏太弱 */
            return;
        }
        if (g_ac_ratio > PPG_MAX_GREEN_AC_RATIO) {
            /* CV 异常大 = 环境光/桌面反光闪烁（50Hz 灯光），不是脉搏。
             * 之前放桌上也有数据就是它——dc 过了门槛但 AC 是灯光噪声。 */
            analysis->reason = PPG_FAIL_UNSTABLE;
            return;
        }

        normalize_signal(green_linear, green_norm, ppg_count, analysis->dc_green);
        moving_average_centered(green_norm, green_smooth, ppg_count, PPG_SMOOTH_HALF_WINDOW);

        /* 诊断：绿光峰峰值占直流多少（脉搏强弱） */
        {
            float gmin = green_smooth[0], gmax = green_smooth[0];
            for (int i = 1; i < ppg_count; i++) {
                if (green_smooth[i] < gmin) gmin = green_smooth[i];
                if (green_smooth[i] > gmax) gmax = green_smooth[i];
            }
            analysis->green_p2p = gmax - gmin;
        }

        /* ---- 路线 1：峰值法（照搬红外路径的成熟逻辑，别各自为政） ---- */
        int hr_peak = 0;
        float sig_mean = 0.0f, sig_std = 0.0f;
        calc_mean_std_float(green_smooth, ppg_count, &sig_mean, &sig_std);
        float thr = sig_mean + fmaxf(sig_std * 0.18f, analysis->green_p2p * 0.07f);
        float prom = fmaxf(sig_std * 0.50f, analysis->green_p2p * 0.15f);

        int peaks[PPG_PEAK_LIST_MAX];
        int pc = detect_peaks(green_smooth, ppg_count, thr, prom, peaks, PPG_PEAK_LIST_MAX);
        /* 关键修复：过滤重搏波/噪声尖峰。之前绿光路径漏了这步，重搏波被当成第二个峰，
         * RR 变短一半，心率飘高（小米 102 vs 这里 136）。红外路径一直有这步，补上。 */
        pc = filter_peaks_by_height(green_smooth, peaks, pc);
        analysis->peak_count = pc;

        if (pc >= 2) {
            int rr_vals[PPG_PEAK_LIST_MAX];
            int rc = 0;
            for (int i = 1; i < pc && rc < PPG_PEAK_LIST_MAX; i++) {
                int gap = peaks[i] - peaks[i - 1];
                if (gap >= RR_MIN_SAMPLES && gap <= RR_MAX_SAMPLES)
                    rr_vals[rc++] = gap;
            }

            /* 漏拍修复：某间隔 ≈ 中位的 2 倍 → 中间漏检一拍，拆半（和红外路径一致） */
            if (rc >= 2) {
                float ref = (rc >= 3)
                                ? median_int_values(rr_vals, rc)
                                : (float)((rr_vals[0] < rr_vals[1]) ? rr_vals[0] : rr_vals[1]);
                if (ref > 1.0f) {
                    for (int i = 0; i < rc; i++) {
                        float r = (float)rr_vals[i];
                        if (r > ref * 1.65f && r < ref * 2.35f)
                            rr_vals[i] = (int)(r * 0.5f + 0.5f);
                    }
                }
            }

            /* 至少 4 个有效间隔才出数（原来 2 个，太早，中位数随峰位置乱跳）。 */
            if (rc >= 4) {
                float rr_med = median_int_values(rr_vals, rc);
                /* 离群剔除：偏离中位 >30% 的间隔丢掉，再取一次中位 */
                int rr_f[PPG_PEAK_LIST_MAX];
                int rfc = 0;
                float rr_lo = rr_med * (1.0f - PPG_RR_OUTLIER_TOL);
                float rr_hi = rr_med * (1.0f + PPG_RR_OUTLIER_TOL);
                for (int i = 0; i < rc; i++)
                    if ((float)rr_vals[i] >= rr_lo && (float)rr_vals[i] <= rr_hi)
                        rr_f[rfc++] = rr_vals[i];

                float rr_final = (rfc >= 3) ? median_int_values(rr_f, rfc) : rr_med;
                if (rr_final > 0.5f) {
                    int hr = (int)((float)PPG_SAMPLE_RATE_HZ * 60.0f / rr_final + 0.5f);
                    if (hr >= PPG_GREEN_HR_MIN && hr <= PPG_GREEN_HR_MAX)
                        hr_peak = hr;
                }
            }
        }

        /* ---- 路线 2：自相关兜底 ---- */
        int hr_acorr = 0;
        float g_lag = 0.0f, g_score = 0.0f;
        if (estimate_hr_autocorr(green_smooth, ppg_count, &g_lag, &g_score)) {
            analysis->acorr_score = g_score;   /* 不管采不采纳都记下来，方便诊断 */
            analysis->acorr_lag = g_lag;
            if (g_score >= PPG_GREEN_MIN_ACORR && g_lag > 0.5f) {
                int hr = (int)((float)PPG_SAMPLE_RATE_HZ * 60.0f / g_lag + 0.5f);
                if (hr >= PPG_GREEN_HR_MIN && hr <= PPG_GREEN_HR_MAX)
                    hr_acorr = hr;
            }
        }

        /* ---- 择优：两条路线互相校验（仅绿光） ----
         * 绿光最典型的错是"数成两倍"：重搏波或噪声让 RR 少一半，心率翻倍（75→150）。
         * 所以两边差得多时先看是不是 2 倍关系，是的话取小的那个，
         * 不要像以前那样无条件信峰值法。 */
        int hr_final = 0;
        if (hr_peak > 0 && hr_acorr > 0) {
            int diff = abs(hr_peak - hr_acorr);
            if (diff <= 12) {
                hr_final = (hr_peak + hr_acorr + 1) / 2;
            } else if (hr_peak >= hr_acorr * 17 / 10 && hr_peak <= hr_acorr * 23 / 10) {
                hr_final = hr_acorr;   /* 峰法多算一倍 → 用自相关 */
            } else if (hr_acorr >= hr_peak * 17 / 10 && hr_acorr <= hr_peak * 23 / 10) {
                hr_final = hr_peak;    /* 自相关锁到二倍周期 → 用峰法 */
            } else {
                hr_final = hr_peak;
            }
        } else if (hr_peak > 0) {
            hr_final = hr_peak;
        } else if (hr_acorr > 0) {
            hr_final = hr_acorr;
        }

        analysis->hr_green = hr_final;
        if (hr_final > 0) {
            analysis->hr = hr_final;
            analysis->hr_valid = true;
            analysis->reason = PPG_FAIL_NONE;
        } else {
            /* 有脉搏但两法都没给出合理值 vs 根本没找到峰 */
            analysis->reason = (pc >= 2) ? PPG_FAIL_BAD_RATIO : PPG_FAIL_NO_PEAKS;
        }
        return;   /* 心率模式到此结束，不跑血氧 */
    }
#endif  /* MAX30101_USE_GREEN：MAX30102 下心率直接走下面的红外路径 */

    if (analysis->dc_ir < PPG_MIN_CONTACT_DC_IR || analysis->dc_red < PPG_MIN_CONTACT_DC_RED) {
        analysis->reason = PPG_FAIL_LOW_DC;   /* 没贴皮肤：直流太小 */
        return;
    }

    /* ADC 顶死（262144 = 18 位满量程）：LED 太亮/漏光，波形被削平。
     * 这种数据算出来的 AC、R、血氧全是假的（日志里曾从平直数据算出 spo2=84），
     * 直接判无效，等自动增益把电流降下来。 */
    if (analysis->dc_ir >= 250000.0f || analysis->dc_red >= 250000.0f) {
        analysis->reason = PPG_FAIL_UNSTABLE;
        return;
    }

    analysis->ir_rms_ratio = analysis->ac_ir / analysis->dc_ir;
    if (analysis->ac_ir < PPG_MIN_IR_AC_COUNTS || analysis->ir_rms_ratio < PPG_MIN_IR_AC_RATIO) {
        analysis->reason = PPG_FAIL_LOW_AC;
        return;
    }

    normalize_signal(ir_linear, ir_norm, ppg_count, analysis->dc_ir);
    normalize_signal(red_linear, red_norm, ppg_count, analysis->dc_red);
    moving_average_centered(ir_norm, ir_smooth, ppg_count, PPG_SMOOTH_HALF_WINDOW);
    moving_average_centered(red_norm, red_smooth, ppg_count, PPG_SMOOTH_HALF_WINDOW);

    float sig_min = ir_smooth[0];
    float sig_max = ir_smooth[0];
    for (int i = 1; i < ppg_count; i++) {
        if (ir_smooth[i] < sig_min) sig_min = ir_smooth[i];
        if (ir_smooth[i] > sig_max) sig_max = ir_smooth[i];
    }
    analysis->ir_p2p_ratio = sig_max - sig_min;
    if (analysis->ir_p2p_ratio < PPG_MIN_IR_P2P_RATIO) {
        analysis->reason = PPG_FAIL_LOW_AC;
        return;
    }
    /* 峰峰值比 DC 还大：空气/噪声被小 DC 放大后的典型形态，不是脉搏 */
    if (analysis->ir_p2p_ratio > PPG_MAX_IR_P2P_RATIO) {
        analysis->reason = PPG_FAIL_UNSTABLE;
        return;
    }

    (void)estimate_hr_autocorr(ir_smooth, ppg_count, &analysis->acorr_lag, &analysis->acorr_score);

    float sig_mean = 0.0f;
    float sig_std = 0.0f;
    calc_mean_std_float(ir_smooth, ppg_count, &sig_mean, &sig_std);
    analysis->peak_threshold = sig_mean + fmaxf(sig_std * 0.18f, analysis->ir_p2p_ratio * 0.07f);
    analysis->peak_prominence = fmaxf(sig_std * 0.50f, analysis->ir_p2p_ratio * 0.15f);

    int peaks[PPG_PEAK_LIST_MAX];
    analysis->peak_count = detect_peaks(ir_smooth, ppg_count, analysis->peak_threshold,
                                        analysis->peak_prominence, peaks, PPG_PEAK_LIST_MAX);
    analysis->peak_count = filter_peaks_by_height(ir_smooth, peaks, analysis->peak_count);

    int rr_values[PPG_PEAK_LIST_MAX];
    for (int i = 1; i < analysis->peak_count; i++) {
        int gap = peaks[i] - peaks[i - 1];
        if (gap >= RR_MIN_SAMPLES && gap <= RR_MAX_SAMPLES) {
            rr_values[analysis->rr_count++] = gap;
        }
    }

    /* ---- 漏拍修复：某个间隔约等于中位的 2 倍 → 中间漏检了一个峰 ----
     * 直接统计会把心率算成一半（“有时候低很多、有时候很准”的主因）。
     * 判断窗口 1.65~2.35 倍，呼吸性窦性心律不齐（RR 波动 ±15%）不会误拆。
     * 只有 2 个间隔时中位会取平均（80 与 160 得 120），所以用较小的那个当参考。 */
    if (analysis->rr_count >= 2) {
        float ref = (analysis->rr_count >= 3)
                        ? median_int_values(rr_values, analysis->rr_count)
                        : (float)((rr_values[0] < rr_values[1]) ? rr_values[0] : rr_values[1]);
        if (ref > 1.0f) {
            for (int i = 0; i < analysis->rr_count; i++) {
                float r = (float)rr_values[i];
                if (r > ref * 1.65f && r < ref * 2.35f) {
                    rr_values[i] = (int)(r * 0.5f + 0.5f);
                }
            }
        }
    }

    if (analysis->rr_count >= HR_MIN_RR_COUNT) {
        float rr_med = median_int_values(rr_values, analysis->rr_count);
        int rr_filtered[PPG_PEAK_LIST_MAX];
        int rr_filtered_count = 0;
        float rr_low = rr_med * (1.0f - PPG_RR_OUTLIER_TOL);
        float rr_high = rr_med * (1.0f + PPG_RR_OUTLIER_TOL);

        for (int i = 0; i < analysis->rr_count; i++) {
            if ((float)rr_values[i] >= rr_low && (float)rr_values[i] <= rr_high) {
                rr_filtered[rr_filtered_count++] = rr_values[i];
            }
        }

        analysis->rr_median = (rr_filtered_count > 0)
                                ? median_int_values(rr_filtered, rr_filtered_count)
                                : rr_med;
        /* 只剩两个间隔时要求它们彼此接近（<=20%），否则宁可不给心率：
         * 90 + 150 这种“漏一拍”的组合取中位会得到 50，不如显示 -- */
        bool pair_ok = true;
        if (rr_filtered_count == 2 &&
            fabsf((float)rr_filtered[0] - (float)rr_filtered[1]) > (float)rr_filtered[0] * 0.20f) {
            pair_ok = false;
        }

        if (rr_filtered_count >= HR_MIN_RR_COUNT && analysis->rr_median > 0.5f && pair_ok) {
            int hr = (int)((float)PPG_SAMPLE_RATE_HZ * 60.0f / analysis->rr_median + 0.5f);
            if (hr < HR_MIN_BPM) hr = HR_MIN_BPM;
            if (hr > HR_MAX_BPM) hr = HR_MAX_BPM;
            analysis->hr = hr;
            analysis->hr_valid = true;
        }
    }

    if (analysis->acorr_lag > 0.5f) {
        int hr_acorr = (int)((float)PPG_SAMPLE_RATE_HZ * 60.0f / analysis->acorr_lag + 0.5f);
        if (hr_acorr >= HR_AUTOCORR_MIN_BPM && hr_acorr <= HR_AUTOCORR_MAX_BPM) {
            if (!analysis->hr_valid) {
                analysis->hr = hr_acorr;
                analysis->hr_valid = true;
            } else if (abs(analysis->hr - hr_acorr) > 12) {
                /* 自相关大约是峰检测的一半 → 它锁到了 2 倍周期（半心率），
                 * 这种情况保留峰检测，否则会出现“平时准、偶尔掉一半”。 */
                if (abs(hr_acorr * 2 - analysis->hr) <= 12) {
                    /* 保留 analysis->hr */
                } else {
                    analysis->hr = hr_acorr;   /* 峰检测漏拍时靠它纠正 */
                }
            } else {
                analysis->hr = (analysis->hr + hr_acorr + 1) / 2;
            }
        }
    }

    if (analysis->spo2_valid) {
        if (analysis->spo2 < 0) analysis->spo2 = 0;
        if (analysis->spo2 > 100) analysis->spo2 = 100;
    }

    float ratio_values[PPG_RATIO_LIST_MAX];
    for (int i = 0; i < analysis->peak_count && analysis->ratio_count < PPG_RATIO_LIST_MAX; i++) {
        int left_bound = (i > 0) ? peaks[i - 1] : (peaks[i] - RR_MAX_SAMPLES);
        int right_bound = (i + 1 < analysis->peak_count) ? peaks[i + 1] : (peaks[i] + RR_MAX_SAMPLES);
        if (left_bound < 0) left_bound = 0;
        if (right_bound >= ppg_count) right_bound = ppg_count - 1;

        int left_valley = find_min_index(ir_smooth, left_bound, peaks[i]);
        int right_valley = find_min_index(ir_smooth, peaks[i], right_bound);
        if (left_valley < 0 || right_valley < 0 || right_valley - left_valley < RR_MIN_SAMPLES / 2) {
            continue;
        }

        float dc_ir_peak = interpolate_raw(ir_linear[left_valley], ir_linear[right_valley],
                                           left_valley, right_valley, peaks[i]);
        float dc_red_peak = interpolate_raw(red_linear[left_valley], red_linear[right_valley],
                                            left_valley, right_valley, peaks[i]);
        float ac_ir_peak = (float)ir_linear[peaks[i]] - dc_ir_peak;
        float ac_red_peak = (float)red_linear[peaks[i]] - dc_red_peak;

        if (dc_ir_peak <= 1.0f || dc_red_peak <= 1.0f || ac_ir_peak <= 1.0f || ac_red_peak <= 1.0f) {
            continue;
        }

        float perf_ir = ac_ir_peak / dc_ir_peak;
        float perf_red = ac_red_peak / dc_red_peak;
        if (perf_ir < PPG_MIN_IR_AC_RATIO * 0.5f) {
            continue;
        }

        float ratio = perf_red / perf_ir;
        if (ratio < SPO2_MIN_R || ratio > SPO2_MAX_R) {
            continue;
        }

        ratio_values[analysis->ratio_count++] = ratio;
    }

    /* ---- 血氧 R 值：逐拍法优先，不够就退回整窗 RMS 比值 ----
     * 逐拍法（峰/谷插值）最准，但依赖峰检测。本机实测峰数只有 4~7 个，
     * 老要求 8 个样本永远凑不满（日志里 Rbeats 一直停在 4），界面就一直"测量中"。
     * 整窗 RMS 比值不依赖峰检测：只要窗口里两路都有明显脉动就能算，作为兜底。 */
    float ratio_use = 0.0f;
    bool  ratio_ok  = false;

    if (ppg_count >= SPO2_MIN_WINDOW_SAMPLES) {
        if (analysis->ratio_count >= SPO2_MIN_RATIO_COUNT) {
            ratio_use = median_float_values(ratio_values, analysis->ratio_count);
            ratio_ok  = true;
        } else if (ppg_count >= SPO2_MIN_RMS_SAMPLES &&
                   analysis->dc_ir > 1.0f && analysis->dc_red > 1.0f) {
            float perf_ir  = analysis->ac_ir  / analysis->dc_ir;
            float perf_red = analysis->ac_red / analysis->dc_red;
            if (perf_ir >= PPG_MIN_IR_AC_RATIO && perf_red >= PPG_MIN_IR_AC_RATIO * 0.5f) {
                float r = perf_red / perf_ir;
                if (r >= SPO2_MIN_R && r <= SPO2_MAX_R) {
                    ratio_use = r;
                    ratio_ok  = true;
                    analysis->ratio_rms = true;   /* 诊断：本次用 RMS 兜底 */
                }
            }
        }
    }

    if (ratio_ok) {
        analysis->ratio_median = ratio_use;
        int spo2 = 0;
#if HEALTH_USE_SPO2_QUADRATIC
        spo2 = (int)(SPO2_QUAD_A * ratio_use * ratio_use +
                     SPO2_QUAD_B * ratio_use + SPO2_QUAD_C);
#else
        spo2 = (int)(104.0f - 17.0f * ratio_use + 0.5f);
#endif
        if (spo2 > SPO2_MAX_VALID) spo2 = SPO2_MAX_VALID;
        if (spo2 < SPO2_MIN_VALID) spo2 = SPO2_MIN_VALID;
        analysis->spo2 = spo2;
        analysis->spo2_valid = true;
    }

    /* ---- 接触兜底：弱信号必须“像脉搏”才给结果 ----
     * 放在桌上时 AC 只是环境光/振动噪声，幅度偶尔也能过前面的门限，
     * 但没有稳定脉动周期——自相关找不到周期时分数是 0。
     * 强信号（PI≥0.3%）不做这项额外要求，避免误杀幅度偏小的真实手腕信号。
     * 判成 weak_signal 后，实时结果会被立即清空（而不是保持 18 秒）。 */
    bool weak_signal = false;
    if ((analysis->hr_valid || analysis->spo2_valid) &&
        analysis->ir_p2p_ratio < PPG_WEAK_PI &&
        analysis->acorr_score < PPG_WEAK_ACORR_MIN) {
        analysis->hr_valid = false;
        analysis->spo2_valid = false;
        analysis->hr = 0;
        analysis->spo2 = 0;
        weak_signal = true;
    }

#if MAX30101_USE_GREEN
    /* ---- 绿光心率（MAX30101）：手腕上绿光信噪比更高，作为最终优先源 ----
     * 只在绿光信号质量够时用；不够就保留上面的红外结果，不影响原有行为。
     * 用自相关（稳健、免阈值调峰），绿光 DC/AC 达标才计算。 */
    {
        float dc_green = calc_dc(green_linear, ppg_count);
        float ac_green = calc_ac(green_linear, ppg_count, dc_green);
        if (dc_green >= PPG_MIN_CONTACT_DC_GREEN &&
            ac_green / dc_green >= PPG_MIN_GREEN_AC_RATIO) {
            normalize_signal(green_linear, green_norm, ppg_count, dc_green);
            moving_average_centered(green_norm, green_smooth, ppg_count, PPG_SMOOTH_HALF_WINDOW);

            float g_lag = 0.0f, g_score = 0.0f;
            if (estimate_hr_autocorr(green_smooth, ppg_count, &g_lag, &g_score) &&
                g_score >= PPG_GREEN_MIN_ACORR) {
                int hr_green = (int)((float)PPG_SAMPLE_RATE_HZ * 60.0f / g_lag + 0.5f);
                analysis->hr_green = hr_green;   /* 诊断：不管采不采纳都记下来 */

                /* 1) 必须落在生理范围（130 以上基本是锁到噪声了） */
                bool plaus = (hr_green >= PPG_GREEN_HR_MIN && hr_green <= PPG_GREEN_HR_MAX);
                /* 2) 红外也有效时，两者不能差太远：差太多说明有一个锁错了，
                 *    宁可保留红外，也不让绿光把数字一下顶到 150。 */
                if (plaus && analysis->hr_valid && analysis->hr > 0 &&
                    abs(hr_green - analysis->hr) > PPG_GREEN_HR_AGREE_TOL)
                    plaus = false;

                if (plaus) {
                    analysis->hr = hr_green;
                    analysis->hr_valid = true;
                    analysis->acorr_lag = g_lag;
                    analysis->acorr_score = g_score;
                }
            }
        }
    }
#endif  /* MAX30101_USE_GREEN */

    if (analysis->hr_valid || analysis->spo2_valid) {
        analysis->reason = PPG_FAIL_NONE;
    } else if (weak_signal) {
        analysis->reason = PPG_FAIL_WEAK_SIGNAL;
    } else if (analysis->peak_count < 2) {
        analysis->reason = PPG_FAIL_NO_PEAKS;
    } else {
        analysis->reason = PPG_FAIL_BAD_RATIO;
    }
}

void Health_Init(void)
{
    memset(&g_health, 0, sizeof(g_health));
    ppg_idx = 0;
    ppg_count = 0;
    s_hr_smoothed_valid = false;
    s_spo2_smoothed_valid = false;
    spo2_seed_reset();
    s_hr_jump_cand = 0;
    s_hr_jump_cnt = 0;
    s_spo2_jump_cand = 0;
    s_spo2_jump_cnt = 0;
    s_no_contact_cnt = 0;
    s_live_hr_miss_count = 0;
    s_live_spo2_miss_count = 0;
    s_bp_smoothed_valid = false;
    s_hr_raw_n = 0;
    s_hr_raw_pos = 0;
    s_spo2_raw_n = 0;
    s_spo2_raw_pos = 0;
    /* 心率校准参数从 NVS 恢复（网页调过就保留） */
    {
        nvs_handle_t h;
        if (nvs_open(HEALTH_NS, NVS_READONLY, &h) == ESP_OK) {
            uint8_t v8 = 0;
            if (nvs_get_u8(h, HR_SMOOTH_KEY, &v8) == ESP_OK && v8 >= 70 && v8 <= 95)
                s_hr_smooth = v8;
            if (nvs_get_u8(h, HR_MAX_KEY, &v8) == ESP_OK && v8 >= 100 && v8 <= 180)
                s_hr_max = v8;
            if (nvs_get_u8(h, HR_MIN_KEY, &v8) == ESP_OK && v8 >= 30 && v8 <= 100)
                s_hr_min = v8;
            uint16_t v16 = 0;
            if (nvs_get_u16(h, CONTACT_DC_KEY, &v16) == ESP_OK && v16 >= 1000 && v16 <= 4000)
                s_contact_dc = (int)v16;
            nvs_close(h);
        }
    }
    /* 最后有效心率/血氧从 NVS 恢复（重启后仍能显示"X 分钟前"） */
    {
        nvs_handle_t h;
        if (nvs_open(HEALTH_NS, NVS_READONLY, &h) == ESP_OK) {
            uint32_t b[4] = {0};
            size_t len = sizeof(b);
            if (nvs_get_blob(h, LAST_VITAL_KEY, b, &len) == ESP_OK && len == sizeof(b)) {
                g_health.heart_rate      = (int)b[0];
                g_health.spo2            = (int)b[1];
                g_health.heart_rate_time = b[2];
                g_health.spo2_time       = b[3];
                if (g_health.heart_rate > 0) g_health.hr_valid = true;
                if (g_health.spo2 > 0)       g_health.spo2_valid = true;
            }
            nvs_close(h);
        }
    }
    steps_load_from_nvs();   /* 步数从 NVS 恢复，重启不再从 0 重记 */
}

void Health_ClearPpgBuffer(void)
{
    /* 自动增益换档后必须清窗口：LED 电流一变，DC 会台阶式跳变，
     * 旧样本混在新窗口里会被当成巨大的“脉搏”。只清窗口，不清显示读数。 */
    ppg_idx = 0;
    ppg_count = 0;
    memset(red_buf, 0, sizeof(red_buf));
    memset(ir_buf, 0, sizeof(ir_buf));
    memset(green_buf, 0, sizeof(green_buf));
    s_hr_smoothed_valid = false;
    s_spo2_smoothed_valid = false;
    s_hr_raw_n = 0;
    s_hr_raw_pos = 0;
    s_spo2_raw_n = 0;
    s_spo2_raw_pos = 0;
    s_hr_jump_cand = 0;
    s_hr_jump_cnt = 0;
    s_spo2_jump_cand = 0;
    s_spo2_jump_cnt = 0;
    spo2_seed_reset();
    s_no_contact_cnt = 0;
}

void Health_Reset(void)
{
    /* 心率/血氧的"最后一次有效值"故意保留：切页、停止后仍要显示，
     * 配合 heart_rate_time / spo2_time 显示"X 分钟前"。
     * 需要真正清空（点"开始"重新测）时调 Health_ClearResults()。 */
    g_health.systolic_bp = 0;
    g_health.diastolic_bp = 0;
    g_health.blood_sugar = 0;
    /* 温湿度是 AHT20 后台常采的环境量，不属于某次 PPG 测量结果，切页时保留，
     * 避免首页在等待下一次采样（≤2s）期间短暂显示 0 */

    g_health.bp_valid = false;
    g_health.bs_valid = false;
    g_health.measuring = false;
    g_health.display_progress = 0;
    /* 新一轮测量的"已出数"标记：清掉，UI 才会在点"开始"后显示"加载中"。
     * 注意只清标记，心率/血氧的读数照旧保留（另一个指标要能看到上次的值）。 */
    g_health.meas_hr_seen = false;
    g_health.meas_spo2_seen = false;

    s_hr_smoothed_valid = false;
    s_spo2_smoothed_valid = false;
    spo2_seed_reset();
    s_hr_jump_cand = 0;
    s_hr_jump_cnt = 0;
    s_spo2_jump_cand = 0;
    s_spo2_jump_cnt = 0;
    s_no_contact_cnt = 0;
    s_live_hr_miss_count = 0;
    s_live_spo2_miss_count = 0;
    s_bp_smoothed_valid = false;
    s_hr_raw_n = 0;
    s_hr_raw_pos = 0;
    s_spo2_raw_n = 0;
    s_spo2_raw_pos = 0;
    ppg_idx = 0;
    ppg_count = 0;
    /* 缓冲也清零：只重置游标的话，窗口里会混进上一次测量的旧样本
     *（表现为切到心率模式后 dcIR 从两千多慢慢衰减到 10）。 */
    memset(red_buf, 0, sizeof(red_buf));
    memset(ir_buf, 0, sizeof(ir_buf));
    memset(green_buf, 0, sizeof(green_buf));
}

/* 测量目标放在 g_health 之外：Health_Reset() 会 memset(g_health)，
 * 目标不能被清掉（进入页面时先设目标、再 reset）。 */
static MeasTarget s_meas_target = MEAS_TARGET_HR;

/* 测血氧时只认血氧：红外/红光通道顺带算出来的心率**不写进 g_health**，
 * 否则"测血氧"看起来把心率也测了一遍。原来的心率读数保持不动（不清零）。 */
static bool hr_update_allowed(void)
{
    return !(g_health.measuring && s_meas_target == MEAS_TARGET_SPO2);
}

void Health_SetMeasTarget(MeasTarget t)
{
    s_meas_target = t;
}

MeasTarget Health_GetMeasTarget(void)
{
    return s_meas_target;
}

void Health_FeedPPG(uint32_t red, uint32_t ir, uint32_t green)
{
    red_buf[ppg_idx] = red;
    ir_buf[ppg_idx] = ir;
    green_buf[ppg_idx] = green;
    ppg_idx = (ppg_idx + 1) % PPG_BUF_SIZE;
    if (ppg_count < PPG_BUF_SIZE) {
        ppg_count++;
    }
}

/* 推入一个原始值，返回最近 3 次的中位数（不足 3 次就按已有数量算） */
static int median_ring_push(int *ring, int *count, int *pos, int depth, int value)
{
    if (depth < 1) depth = 1;
    if (depth > MED_RING_MAX) depth = MED_RING_MAX;

    ring[*pos] = value;
    *pos = (*pos + 1) % depth;
    if (*count < depth) {
        (*count)++;
    }

    int n = *count;
    int tmp[MED_RING_MAX];
    for (int i = 0; i < n; i++) {
        tmp[i] = ring[i];
    }

    for (int i = 1; i < n; i++) {
        int v = tmp[i];
        int j = i - 1;
        while (j >= 0 && tmp[j] > v) {
            tmp[j + 1] = tmp[j];
            j--;
        }
        tmp[j + 1] = v;
    }

    if ((n & 1) != 0) {
        return tmp[n / 2];
    }
    return (tmp[n / 2 - 1] + tmp[n / 2] + 1) / 2;
}

void Health_CalcHrSpo2(void)
{
    PpgAnalysis analysis;
    analyze_ppg_window(&analysis);
    log_ppg_analysis("final", &analysis);

    /* 只清"本次有效"标志，不动数值和时间戳：
     * 一次没测到不能把上次的真实读数抹掉（测过就应一直有数据，
     * 只有超过 24 小时才由 UI 隐藏）。 */
    g_health.hr_valid = false;
    g_health.spo2_valid = false;

    if (analysis.hr_valid && hr_update_allowed()) {
        int hr_in = median_ring_push(s_hr_raw, &s_hr_raw_n, &s_hr_raw_pos, HR_MED_RING, analysis.hr);
        if (!s_hr_smoothed_valid) {
            s_hr_smoothed = hr_in;
            s_hr_smoothed_valid = true;
        } else {
            s_hr_smoothed = (int)(HR_SMOOTH_ALPHA * (float)s_hr_smoothed +
                                  (1.0f - HR_SMOOTH_ALPHA) * (float)hr_in + 0.5f);
        }
        /* 硬限幅：平滑值不能越过当前上下限（改上限后旧高值衰减时尤其重要） */
        if (s_hr_smoothed < s_hr_min) s_hr_smoothed = s_hr_min;
        if (s_hr_smoothed > s_hr_max) s_hr_smoothed = s_hr_max;
        g_health.heart_rate = s_hr_smoothed;
        g_health.meas_hr_seen = true;
        g_health.heart_rate_time = (uint32_t)time(NULL);
        g_health.hr_valid = true;
    }

    if (analysis.spo2_valid) {
        int spo2_in = median_ring_push(s_spo2_raw, &s_spo2_raw_n, &s_spo2_raw_pos, SPO2_MED_RING, analysis.spo2);

        /* 血氧跳变保护：偶发坏帧会让 91 一下跳到 100。
         * 偏离当前显示 >3% 时，要连续两帧都这样才认。 */
        bool accept = true;
        if (s_spo2_smoothed_valid) {
            if (abs(spo2_in - s_spo2_smoothed) > 3) {
                if (spo2_in == s_spo2_jump_cand) {
                    s_spo2_jump_cnt++;
                } else {
                    s_spo2_jump_cand = spo2_in;
                    s_spo2_jump_cnt = 1;
                }
                if (s_spo2_jump_cnt < 2)
                    accept = false;
            } else {
                s_spo2_jump_cand = 0;
                s_spo2_jump_cnt = 0;
            }
        }

        if (accept) {
            if (!s_spo2_smoothed_valid) {
                s_spo2_smoothed = spo2_in;
                s_spo2_smoothed_valid = true;
            } else {
                s_spo2_smoothed = (int)(SPO2_SMOOTH_ALPHA * (float)s_spo2_smoothed +
                                        (1.0f - SPO2_SMOOTH_ALPHA) * (float)spo2_in + 0.5f);
            }
            if (s_spo2_smoothed < 0) s_spo2_smoothed = 0;
            if (s_spo2_smoothed > 100) s_spo2_smoothed = 100;
            g_health.spo2 = s_spo2_smoothed;
            g_health.meas_spo2_seen = true;
            g_health.spo2_time = (uint32_t)time(NULL);
            g_health.spo2_valid = true;
        }
    }
}

void Health_CalcHrSpo2Live(void)
{
    PpgAnalysis analysis;
    analyze_ppg_window(&analysis);
    log_ppg_analysis("live", &analysis);

    /* 没接触皮肤 / 找不到脉搏 / 信号离谱：本次结果作废（不更新读数）。
     * 注意：**不清 g_health 里的数值**——测过就保留，UI 用"X 分钟前"表示新旧，
     * 超过 24 小时才隐藏。放在桌上时不会刷新出新数字，但也不会把历史读数抹掉。
     * 只有“确实有脉搏、只是这一刻质量差”才走下面的保持逻辑，
     * 所以这里不含 peak_not_enough / ratio_invalid。 */
    bool no_signal = (analysis.reason == PPG_FAIL_LOW_DC ||
                      analysis.reason == PPG_FAIL_LOW_AC ||
                      analysis.reason == PPG_FAIL_UNSTABLE ||
                      analysis.reason == PPG_FAIL_WEAK_SIGNAL);

    if (no_signal) {
        if (s_no_contact_cnt < 255) s_no_contact_cnt++;   /* 未佩戴/未贴紧计数 */
        /* 关键：这里不清 heart_rate / spo2。
         * 没接触只代表"这一次没测到"，上次的真实读数 + 时间戳必须留着，
         * UI 用"X 分钟前"表达新旧，超过 24 小时才隐藏。 */
        g_health.hr_valid = false;
        g_health.spo2_valid = false;
        s_live_hr_miss_count = 0;
        s_live_spo2_miss_count = 0;
        s_hr_smoothed_valid = false;
        s_spo2_smoothed_valid = false;
    spo2_seed_reset();
        s_hr_raw_n = 0;
        s_hr_raw_pos = 0;
        s_spo2_raw_n = 0;
        s_spo2_raw_pos = 0;
        return;
    }

    if (analysis.hr_valid) {
        s_no_contact_cnt = 0;   /* 有脉搏了，说明贴着 */
        /* 测血氧时红外通道顺带算出的心率**不写入**：只测血氧就只更新血氧。
         * 但"贴着"的判定（s_no_contact_cnt）仍要做，否则会误报"未佩戴"。 */
        if (hr_update_allowed()) {
            int hr_in = median_ring_push(s_hr_raw, &s_hr_raw_n, &s_hr_raw_pos, HR_MED_RING, analysis.hr);

            /* 大跳变保护：先看看是不是“偶发漏拍”造成的突降/突升。
             * 偏离当前显示 >20%（至少 8bpm）时，连续两帧都这样才认；
             * 只差一两帧的抖动不会让屏幕数字跳一下。 */
            bool accept = true;
            if (s_hr_smoothed_valid) {
                int base = s_hr_smoothed;
                int tol = base / 5;
                if (tol < 8) tol = 8;
                if (abs(hr_in - base) > tol) {
                    if (hr_in == s_hr_jump_cand) {
                        s_hr_jump_cnt++;
                    } else {
                        s_hr_jump_cand = hr_in;
                        s_hr_jump_cnt = 1;
                    }
                    if (s_hr_jump_cnt < 2) {
                        accept = false;
                    }
                } else {
                    s_hr_jump_cand = 0;
                    s_hr_jump_cnt = 0;
                    s_spo2_jump_cand = 0;
                    s_spo2_jump_cnt = 0;
                }
            }

            if (accept) {
                if (!s_hr_smoothed_valid) {
                    s_hr_smoothed = hr_in;
                    s_hr_smoothed_valid = true;
                } else {
                    s_hr_smoothed = (int)(HR_SMOOTH_ALPHA * (float)s_hr_smoothed +
                                          (1.0f - HR_SMOOTH_ALPHA) * (float)hr_in + 0.5f);
                }
                /* 硬限幅，同上：越过上下限的一律拉回边界 */
                if (s_hr_smoothed < s_hr_min) s_hr_smoothed = s_hr_min;
                if (s_hr_smoothed > s_hr_max) s_hr_smoothed = s_hr_max;
                g_health.heart_rate = s_hr_smoothed;
                g_health.meas_hr_seen = true;
                g_health.heart_rate_time = (uint32_t)time(NULL);
                g_health.hr_valid = true;      /* 连续测量时也让“有效”跟着实时结果走 */
                g_health.hr_seq++;             /* 新结果：界面据此只把"新值"计入历史 */
                s_live_hr_miss_count = 0;
            }
        }
    } else {
        if (++s_live_hr_miss_count > LIVE_RESULT_HOLD_FRAMES) {
            g_health.hr_valid = false;   /* 只标"本次无效"，数值保留 */
        }
    }

    if (analysis.spo2_valid) {
        int spo2_in = median_ring_push(s_spo2_raw, &s_spo2_raw_n, &s_spo2_raw_pos, SPO2_MED_RING, analysis.spo2);
        s_live_spo2_miss_count = 0;

        if (!s_spo2_smoothed_valid) {
            /* 首次出数：等缓冲写满（6 秒）+ 两帧接近，再一次性亮出稳定值。
             * 这样屏幕上不会出现 89→90→91 往上爬的过程。 */
            if (Health_GetPpgCount() >= PPG_BUF_SIZE) {
                spo2_seed_push(spo2_in);
                if (spo2_seed_ready()) {
                    s_spo2_smoothed = (s_spo2_seed[0] + s_spo2_seed[1] + 1) / 2;
                    s_spo2_smoothed_valid = true;
                    if (s_spo2_smoothed < 0) s_spo2_smoothed = 0;
                    if (s_spo2_smoothed > 100) s_spo2_smoothed = 100;
                    g_health.spo2 = s_spo2_smoothed;
                    g_health.meas_spo2_seen = true;
                    g_health.spo2_time = (uint32_t)time(NULL);
                    g_health.spo2_valid = true;
                    g_health.spo2_seq++;
                }
            }
        } else {
            s_spo2_smoothed = (int)(SPO2_SMOOTH_ALPHA * (float)s_spo2_smoothed +
                                    (1.0f - SPO2_SMOOTH_ALPHA) * (float)spo2_in + 0.5f);
            if (s_spo2_smoothed < 0) s_spo2_smoothed = 0;
            if (s_spo2_smoothed > 100) s_spo2_smoothed = 100;
            g_health.spo2 = s_spo2_smoothed;
            g_health.meas_spo2_seen = true;
            g_health.spo2_time = (uint32_t)time(NULL);
            g_health.spo2_valid = true;
            g_health.spo2_seq++;
        }
    } else {
        if (++s_live_spo2_miss_count > LIVE_RESULT_HOLD_FRAMES) {
            g_health.spo2_valid = false;   /* 只标"本次无效"，数值保留 */
        }
    }
}

#define BP_SBP_MIN  90
#define BP_SBP_MAX  160
#define BP_DBP_MIN  55
#define BP_DBP_MAX  100

static void clamp_bp(int *sbp, int *dbp)
{
    if (*sbp < BP_SBP_MIN) *sbp = BP_SBP_MIN;
    if (*sbp > BP_SBP_MAX) *sbp = BP_SBP_MAX;
    if (*dbp < BP_DBP_MIN) *dbp = BP_DBP_MIN;
    if (*dbp > BP_DBP_MAX) *dbp = BP_DBP_MAX;
}

void Health_EstimateBP(void)
{
    if (!g_health.hr_valid) {
        g_health.systolic_bp = 0;
        g_health.diastolic_bp = 0;
        g_health.bp_valid = false;
        return;
    }

    int hr = g_health.heart_rate;
    int sbp = (int)(82.0f + 0.45f * (float)(hr - 60) + 0.5f);
    int dbp = (int)(52.0f + 0.32f * (float)(hr - 60) + 0.5f);
    clamp_bp(&sbp, &dbp);

    g_health.systolic_bp = sbp;
    g_health.diastolic_bp = dbp;
    g_health.bp_valid = true;
}

void Health_EstimateBPLive(void)
{
    int hr = g_health.heart_rate;
    if (hr < HR_MIN_BPM || hr > HR_MAX_BPM) {
        return;
    }

    int sbp = (int)(82.0f + 0.45f * (float)(hr - 60) + 0.5f);
    int dbp = (int)(52.0f + 0.32f * (float)(hr - 60) + 0.5f);
    clamp_bp(&sbp, &dbp);

    if (!s_bp_smoothed_valid) {
        s_sbp_smoothed = sbp;
        s_dbp_smoothed = dbp;
        s_bp_smoothed_valid = true;
    } else {
        s_sbp_smoothed = (int)(BP_SMOOTH_ALPHA * (float)s_sbp_smoothed +
                               (1.0f - BP_SMOOTH_ALPHA) * (float)sbp + 0.5f);
        s_dbp_smoothed = (int)(BP_SMOOTH_ALPHA * (float)s_dbp_smoothed +
                               (1.0f - BP_SMOOTH_ALPHA) * (float)dbp + 0.5f);
    }

    g_health.systolic_bp = s_sbp_smoothed;
    g_health.diastolic_bp = s_dbp_smoothed;
}

#define BS_BASE_MMOL    4.8f
#define BS_PI_COEF      12.0f
#define BS_MIN_MMOL     3.5f
#define BS_MAX_MMOL     7.5f

void Health_EstimateBS(void)
{
    if (ppg_count < PPG_MIN_ANALYSIS_SAMPLES) {
        g_health.blood_sugar = 0;
        g_health.bs_valid = false;
        return;
    }

    copy_ring_to_linear(red_buf, ir_buf, green_buf, red_linear, ir_linear, green_linear, ppg_count, ppg_idx);
    float dc_ir = calc_dc(ir_linear, ppg_count);
    float ac_ir = calc_ac(ir_linear, ppg_count, dc_ir);
    if (dc_ir < PPG_MIN_CONTACT_DC_IR) {
        g_health.blood_sugar = 0;
        g_health.bs_valid = false;
        return;
    }

    float pi = ac_ir / dc_ir;
    float bs = BS_BASE_MMOL + pi * BS_PI_COEF;
    if (bs < BS_MIN_MMOL) bs = BS_MIN_MMOL;
    if (bs > BS_MAX_MMOL) bs = BS_MAX_MMOL;
    g_health.blood_sugar = bs;
    g_health.bs_valid = true;
}

void Health_EstimateBSLive(void)
{
    if (ppg_count < PPG_MIN_ANALYSIS_SAMPLES) {
        return;
    }

    copy_ring_to_linear(red_buf, ir_buf, green_buf, red_linear, ir_linear, green_linear, ppg_count, ppg_idx);
    float dc_ir = calc_dc(ir_linear, ppg_count);
    float ac_ir = calc_ac(ir_linear, ppg_count, dc_ir);
    if (dc_ir < PPG_MIN_CONTACT_DC_IR) {
        return;
    }

    float pi = ac_ir / dc_ir;
    float bs = BS_BASE_MMOL + pi * BS_PI_COEF;
    if (bs < BS_MIN_MMOL) bs = BS_MIN_MMOL;
    if (bs > BS_MAX_MMOL) bs = BS_MAX_MMOL;
    g_health.blood_sugar = bs;
}

void Health_MeasureTemperature(void)
{
    float temp = 0.0f;
    float hum = 0.0f;
    if (!AHT20_Read(&temp, &hum)) {
        g_health.body_temp = 0;
        g_health.temp_valid = false;
        g_health.humidity = 0;
        g_health.hum_valid = false;
        printf("[SENSOR] AHT20 read failed\n");
        return;
    }

    if (temp >= HEALTH_BODY_TEMP_MIN_C && temp <= HEALTH_BODY_TEMP_MAX_C) {
        g_health.body_temp = temp;
        g_health.temp_valid = true;
    } else {
        g_health.body_temp = 0;
        g_health.temp_valid = false;
    }

    if (hum >= 0.0f && hum <= 100.0f) {
        g_health.humidity = hum;
        g_health.hum_valid = true;
    } else {
        g_health.humidity = 0;
        g_health.hum_valid = false;
    }

    printf("[SENSOR] AHT20 temp=%.2f C (%s) humidity=%.1f %%RH (%s)\n",
           (double)temp, g_health.temp_valid ? "valid" : "invalid",
           (double)hum, g_health.hum_valid ? "valid" : "invalid");
}
