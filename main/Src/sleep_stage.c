/*
 * 睡眠分期实现（演示级）：用重力方向判翻身，连续静止够久就判深睡。
 * 算法说明与阈值含义见 Inc/sleep_stage.h。
 */
#include "Inc/sleep_stage.h"
#include "Inc/health.h"     /* g_health.heart_rate / hr_valid */
#include <math.h>           /* sqrtf */
#include <time.h>           /* 今日日期，用于跨天重置累计 */
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "SLEEPSTG";

/* ---------------- 可调阈值 ---------------- */
#define TURN_COS           0.94f      /* 与基准姿态夹角 >20°（cos20°≈0.940）算翻身 */
#define TURN_CONFIRM_SEC   2          /* 连续 2 秒超出才确认，滤掉手抖和单次毛刺 */
#define DEEP_REQUIRED_SEC  (10 * 60)  /* 连续静止满 10 分钟 → 深睡 */
#define HR_DEV_LIMIT       10         /* 心率比基线高/低 10bpm 以上算不平稳 */
#define HR_STALE_SEC       (15 * 60)  /* 15 分钟内没新心率就不用它做门控 */
#define HR_UNSTABLE_HOLD   (5 * 60)   /* 心跳不平稳后，冷却 5 分钟不判深睡 */
#define NVS_NS             "slp"
#define NVS_KEY_DEEP       "deep"
#define NVS_KEY_DAY        "day"
#define NVS_SAVE_PERIOD    (5 * 60)   /* 每 5 分钟落一次盘，掉电最多丢 5 分钟 */

/* ---------------- 运行状态 ---------------- */
static bool     s_on;
static bool     s_inited;
static float    gx, gy, gz;      /* 低通后的重力方向（单位向量） */
static float    bx, by, bz;      /* 基准姿态，翻身时更新 */
static uint8_t  turn_cnt;        /* 连续超阈值秒数 */
static uint32_t still_sec;       /* 距上次翻身的秒数 */
static uint32_t deep_sec;        /* 今日累计深睡秒数 */
static uint32_t run_sec;         /* 本次已运行秒数 */
static uint32_t turns;           /* 今夜翻身次数 */
static bool     s_deep;

static bool     hr_seen;
static int      hr_ema;
static int      hr_last_val;     /* 上一次参与计算的心率值（用于识别"有新读数"） */
static uint32_t hr_last_sec;
static uint32_t hr_unstable_until;

static int today_key(void)
{
    time_t t = time(NULL);
    struct tm *lt = localtime(&t);
    if (lt == NULL || t < 1600000000)
        return 0;
    return (lt->tm_year + 1900) * 10000 + (lt->tm_mon + 1) * 100 + lt->tm_mday;
}

static void stage_save(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_u32(h, NVS_KEY_DEEP, deep_sec);
    nvs_set_i32(h, NVS_KEY_DAY, today_key());
    nvs_commit(h);
    nvs_close(h);
}

void SLEEPSTAGE_Start(void)
{
    s_on     = true;
    s_inited = false;
    turn_cnt = 0;
    still_sec = 0;
    run_sec   = 0;
    turns     = 0;
    s_deep    = false;
    hr_seen   = false;
    hr_ema    = 0;
    hr_last_val = 0;
    hr_last_sec = 0;
    hr_unstable_until = 0;

    /* 同一天内重启（半夜断电/重启）接着上次的累计，不要从 0 重数 */
    deep_sec = 0;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        int32_t day = 0;
        uint32_t d = 0;
        if (nvs_get_i32(h, NVS_KEY_DAY, &day) == ESP_OK &&
            nvs_get_u32(h, NVS_KEY_DEEP, &d) == ESP_OK &&
            day == today_key() && d < 24u * 3600u)
            deep_sec = d;
        nvs_close(h);
    }
    ESP_LOGI(TAG, "开始记录，今日深睡已累计 %u 秒", (unsigned)deep_sec);
}

void SLEEPSTAGE_Stop(void)
{
    if (!s_on)
        return;
    s_on = false;
    stage_save();
    ESP_LOGI(TAG, "结束：本次 %u 分钟，深睡 %u 分钟，翻身 %u 次",
             (unsigned)(run_sec / 60), (unsigned)(deep_sec / 60), (unsigned)turns);
}

void SLEEPSTAGE_Tick1s(int16_t ax, int16_t ay, int16_t az)
{
    if (!s_on)
        return;

    run_sec++;

    /* 每 5 分钟落一次盘 */
    if (run_sec % NVS_SAVE_PERIOD == 0)
        stage_save();

    float fx = (float)ax, fy = (float)ay, fz = (float)az;
    float n = sqrtf(fx * fx + fy * fy + fz * fz);

    /* 数据无效（没装 MPU / 总线读失败）：当成"没动"处理。
     * 这样即使没有 IMU，深睡判定也能按时间推进，演示不会卡在 0。 */
    if (n < 300.0f) {
        still_sec++;
        if (still_sec >= DEEP_REQUIRED_SEC) {
            if (!s_deep)
                ESP_LOGI(TAG, "无可用的加速度数据，按静止累计进入深睡");
            s_deep = true;
            deep_sec++;
        }
        return;
    }

    fx /= n; fy /= n; fz /= n;

    if (!s_inited) {
        gx = bx = fx;
        gy = by = fy;
        gz = bz = fz;
        s_inited = true;
        still_sec++;
        return;
    }

    /* 低通滤掉手抖/呼吸带来的小幅晃动，只保留"身体朝向" */
    gx += (fx - gx) * 0.35f;
    gy += (fy - gy) * 0.35f;
    gz += (fz - gz) * 0.35f;

    float nb = sqrtf(bx * bx + by * by + bz * bz);
    if (nb < 0.1f)
        nb = 1.0f;
    float cos_base = (gx * bx + gy * by + gz * bz) / nb;   /* g 已是单位向量 */

    if (cos_base < TURN_COS) {
        /* 方向明显变了：连续够久才算一次翻身，否则可能是抬手之类的瞬时动作 */
        if (++turn_cnt >= TURN_CONFIRM_SEC) {
            bx = gx; by = gy; bz = gz;
            still_sec = 0;
            turn_cnt  = 0;
            turns++;
            s_deep = false;           /* 一翻身就退出深睡，重新累计 */
            return;
        }
    } else {
        turn_cnt = 0;
        still_sec++;

        /* 心率平稳度：只在最近有过"新的"读数时才作为附加条件。
         * 注意要按"数值变化"判断有没有新读数——g_health.hr_valid 会一直保持为真，
         * 若每拍都刷新时间戳，心率会永远显得"新鲜"，这个条件就形同虚设。 */
        if (g_health.hr_valid && g_health.heart_rate > 0) {
            int hr = g_health.heart_rate;
            if (hr != hr_last_val) {
                hr_last_val = hr;
                hr_last_sec = run_sec;
                if (!hr_seen) {
                    hr_seen = true;
                    hr_ema  = hr;
                } else {
                    if (fabsf((float)(hr - hr_ema)) > (float)HR_DEV_LIMIT)
                        hr_unstable_until = run_sec + HR_UNSTABLE_HOLD;
                    hr_ema = (hr_ema * 7 + hr) / 8;   /* 慢跟随，避免基线被带着跑 */
                }
            }
        }

        /* 没有新鲜心率时只看姿态；有读数但不平稳，这段时间不计入深睡 */
        bool hr_fresh = hr_seen && (run_sec - hr_last_sec) < HR_STALE_SEC;
        bool hr_ok    = hr_fresh ? (run_sec >= hr_unstable_until) : true;

        if (still_sec >= DEEP_REQUIRED_SEC && hr_ok) {
            if (!s_deep)
                ESP_LOGI(TAG, "连续静止 %u 分钟，进入深睡", (unsigned)(still_sec / 60));
            s_deep = true;
            deep_sec++;
        } else {
            s_deep = false;
        }
    }
}

bool SLEEPSTAGE_IsDeep(void)
{
    return s_deep;
}

bool SLEEPSTAGE_IsActive(void)
{
    return s_on;
}

uint32_t SLEEPSTAGE_GetStillSec(void)
{
    return still_sec;
}

uint32_t SLEEPSTAGE_GetDeepSec(void)
{
    return deep_sec;
}

uint32_t SLEEPSTAGE_GetTurnCount(void)
{
    return turns;
}
