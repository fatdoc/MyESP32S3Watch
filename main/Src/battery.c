/*
 * 电池电压检测（ADC 采样 + 分压换算 + 电量估算）
 */
#include "Inc/battery.h"                 /* BATTERY_* 宏与 API 声明 */
#include "esp_adc/adc_oneshot.h"         /* adc_oneshot_* 单次采样 */
#include "esp_adc/adc_cali.h"            /* adc_cali_raw_to_voltage */
#include "esp_adc/adc_cali_scheme.h"     /* 曲线拟合校准创建 */
#include "esp_timer.h"                   /* esp_timer_get_time：用于百分比输出限速 */
#include <stdio.h>                       /* printf 打印校准结果 */

#define ADC_SAMPLES  24   /* 单次读电压：多次 ADC 平均，略增可抑毛刺 */
#define MV_EMA_SHIFT 4u   /* 低通系数 1/16：新样占 1/16，减轻负载波动导致的百分比来回跳 */
/* 百分比输出的“稳住”策略：
 * - 刷新过快时（UI 每帧调用）用时间门限限速更新
 * - 小幅波动（±1%）不更新（滞回）
 * - 大变化允许快速跟随，但仍受单次最大步进限制，避免突跳
 */
#define PCT_UPDATE_MIN_MS     600u  /* 正常情况下最小更新间隔（ms） */
#define PCT_HYSTERESIS_PCT    1u    /* 小于等于该幅度的变化忽略（%） */
#define PCT_FAST_DIFF_PCT     6u    /* 差值超过该阈值，允许更快跟随 */
#define PCT_MAX_STEP_PER_UPD  2u    /* 单次最多变化步进（%），避免视觉突跳 */

static adc_oneshot_unit_handle_t s_adc_handle = NULL; /* ADC1 单元句柄 */
static adc_cali_handle_t s_cali_handle = NULL;       /* 校准方案句柄，可能创建失败 */
static bool s_cali_valid = false;                     /* 是否可用 raw→mV 校准 */
static uint32_t s_mv_ema = 0;                         /* 电池端 mV 指数平滑状态 */
static bool s_mv_ema_inited = false;                  /* 首帧用瞬时电压初始化，避免从 0 爬升过慢 */
static uint8_t s_pct_stable = 0;                      /* 稳态百分比输出 */
static bool s_pct_inited = false;
static uint32_t s_pct_last_ms = 0;

/** 配置 ADC1_CH6（GPIO7）与校准方案 */
void Battery_Init(void)
{
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,          /* 使用 ADC1（与 GPIO7 通道对应） */
    };
    adc_oneshot_new_unit(&unit_cfg, &s_adc_handle); /* 创建 one-shot 单元实例 */

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,       /* 衰减约 0~3.3V 量程 */
        .bitwidth = ADC_BITWIDTH_12,    /* 12 位分辨率 */
    };
    adc_oneshot_config_channel(s_adc_handle, ADC_CHANNEL_6, &chan_cfg); /* 绑定 CH6=GPIO7 */

    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,          /* 与采样单元一致 */
        .atten = ADC_ATTEN_DB_12,       /* 与通道衰减一致 */
        .bitwidth = ADC_BITWIDTH_12,    /* 与位宽一致 */
    };
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali_handle) == ESP_OK) { /* 尝试创建拟合校准 */
        s_cali_valid = true;            /* 成功则后续走校准转电压 */
    }

    printf("\r\n电池 ADC 初始化，校准: %s", s_cali_valid ? "OK" : "NO"); /* 人机可读状态 */

    /* ADC 刚上电的头几次转换会偏低（采样保持/参考还没稳），如果直接拿第一次
     * 结果做 EMA 初值、再被“每次最多 2%”的限速放大，界面就会从 2% 一路爬到真实值。
     * 这里先丢几次采样，再把电压/百分比状态预置成当前值。 */
    int warm_raw = 0;
    for (int i = 0; i < 8; i++)
        adc_oneshot_read(s_adc_handle, ADC_CHANNEL_6, &warm_raw);
    (void)Battery_GetVoltageMV();   /* 初始化 mV 平滑状态 */
    (void)Battery_GetPercent();     /* 初始化百分比稳态值，首屏直接显示真实电量 */
}

/** 多次采样平均 → ADC 端 mV → 乘分压比得电池端 mV */
uint32_t Battery_GetVoltageMV(void)
{
    if (s_adc_handle == NULL)           /* 未初始化 */
        return 0;                       /* 返回 0 表示无效 */

    int sum = 0;                        /* 原始码累加 */
    for (int i = 0; i < ADC_SAMPLES; i++) { /* 循环采样 */
        int raw = 0;                    /* 单次原始读数 */
        adc_oneshot_read(s_adc_handle, ADC_CHANNEL_6, &raw); /* 读 CH6 */
        sum += raw;                     /* 累加 */
    }
    int avg_raw = sum / ADC_SAMPLES;    /* 算术平均原始值 */

    int voltage_mv = 0;                 /* ADC 引脚处电压 mV */
    if (s_cali_valid) {                 /* 有校准曲线 */
        adc_cali_raw_to_voltage(s_cali_handle, avg_raw, &voltage_mv); /* 官方曲线换算 */
    } else {
        voltage_mv = (int)((float)avg_raw / 4095.0f * 3100.0f); /* 线性近似满量程 3.1V */
    }

    uint32_t battery_mv = (uint32_t)(voltage_mv * BATTERY_DIVIDER_RATIO * BATTERY_CAL_FACTOR); /* 还原电池端瞬时电压（含一点校准） */

    /* 首次采样打印一次明细：raw / ADC 引脚电压 / 还原后的电池电压，方便对照万用表核查分压比 */
    static bool s_first_log = true;
    if (s_first_log) {
        s_first_log = false;
        printf("\r\n电池采样: raw=%d 引脚=%dmV 电池=%lumV\r\n", avg_raw, voltage_mv, (unsigned long)battery_mv);
    }

    if (!s_mv_ema_inited) {             /* 首次有效读数：直接跟随，便于上电快速稳定 */
        s_mv_ema = battery_mv;
        s_mv_ema_inited = true;
    } else {
        /* EMA：s_mv_ema += (battery_mv - s_mv_ema) / 2^MV_EMA_SHIFT */
        uint32_t k = (1u << MV_EMA_SHIFT);
        s_mv_ema = (s_mv_ema * (k - 1u) + battery_mv + (k / 2u)) / k;
    }
    return s_mv_ema;                    /* 返回平滑后的 mV，百分比由此推导，界面与上报一致 */
}

/* 锂电池电压到百分比经验表：非线性曲线分段 */
static const struct {
    uint16_t mv;                        /* 电池电压毫伏 */
    uint8_t  pct;                       /* 对应电量百分比 */
} s_volt_pct_table[] = {
    { 3000,   0 }, { 3080,   2 }, { 3160,   4 }, { 3240,   6 }, { 3320,   8 }, { 3400,  10 },
    { 3436,  12 }, { 3472,  14 }, { 3508,  16 }, { 3544,  18 }, { 3580,  20 }, { 3602,  22 },
    { 3624,  24 }, { 3646,  26 }, { 3668,  28 }, { 3680,  30 }, { 3692,  32 }, { 3704,  34 },
    { 3716,  36 }, { 3728,  38 }, { 3740,  40 }, { 3748,  42 }, { 3756,  44 }, { 3764,  46 },
    { 3772,  48 }, { 3780,  50 }, { 3788,  52 }, { 3796,  54 }, { 3804,  56 }, { 3812,  58 },
    { 3820,  60 }, { 3828,  62 }, { 3836,  64 }, { 3844,  66 }, { 3852,  68 }, { 3860,  70 },
    { 3872,  72 }, { 3884,  74 }, { 3896,  76 }, { 3908,  78 }, { 3920,  80 }, { 3936,  82 },
    { 3952,  84 }, { 3968,  86 }, { 3984,  88 }, { 4020,  90 }, { 4036,  92 }, { 4052,  94 },
    { 4068,  96 }, { 4084,  98 }, { 4200, 100 },
};
#define VOLT_PCT_TABLE_SIZE  (sizeof(s_volt_pct_table) / sizeof(s_volt_pct_table[0])) /* 表项个数 */

/** 查表 + 相邻两点线性插值得 0~100% */
uint8_t Battery_GetPercent(void)
{
    uint32_t mv = Battery_GetVoltageMV(); /* 当前电池电压 */

    if (mv <= s_volt_pct_table[0].mv)     /* 低于表最小电压 */
        return 0;                         /* 视为 0% */
    if (mv >= s_volt_pct_table[VOLT_PCT_TABLE_SIZE - 1].mv) /* 高于或等于满电电压 */
        return 100;                       /* 100% */

    uint8_t raw_pct = 0;
    for (size_t i = 0; i < VOLT_PCT_TABLE_SIZE - 1; i++) { /* 遍历相邻区间 */
        uint16_t v0 = s_volt_pct_table[i].mv;     /* 区间左端电压 */
        uint16_t v1 = s_volt_pct_table[i + 1].mv; /* 区间右端电压 */
        if (mv >= v0 && mv <= v1) {       /* mv 落在此段 */
            uint8_t p0 = s_volt_pct_table[i].pct;     /* 左端百分比 */
            uint8_t p1 = s_volt_pct_table[i + 1].pct; /* 右端百分比 */
            if (v1 == v0)                 /* 退化避免除零 */
                raw_pct = p1;
            else
                raw_pct = (uint8_t)(p0 + (uint32_t)(mv - v0) * (p1 - p0) / (v1 - v0)); /* 线性插值 */
            break;
        }
    }

    /* ---------- 稳态输出：滞回 + 限速 + 步进限制 ---------- */
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
    if (!s_pct_inited) {
        s_pct_stable = raw_pct;
        s_pct_inited = true;
        s_pct_last_ms = now_ms;
        return s_pct_stable;
    }

    int diff = (int)raw_pct - (int)s_pct_stable;
    int adiff = diff >= 0 ? diff : -diff;

    /* 小幅波动直接忽略（避免 1% 来回跳） */
    if ((uint32_t)adiff <= PCT_HYSTERESIS_PCT) {
        return s_pct_stable;
    }

    uint32_t elapsed = now_ms - s_pct_last_ms;
    bool allow_fast = ((uint32_t)adiff >= PCT_FAST_DIFF_PCT);
    if (!allow_fast && elapsed < PCT_UPDATE_MIN_MS) {
        return s_pct_stable;
    }

    int step = adiff;
    if ((uint32_t)step > PCT_MAX_STEP_PER_UPD)
        step = (int)PCT_MAX_STEP_PER_UPD;
    if (diff < 0)
        step = -step;

    int next = (int)s_pct_stable + step;
    if (next < 0) next = 0;
    if (next > 100) next = 100;
    s_pct_stable = (uint8_t)next;
    s_pct_last_ms = now_ms;
    return s_pct_stable;
}
