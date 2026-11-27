/*
*********************************************************************************************************
*	文 件 名: health.h
*	功能说明: 健康数据算法头文件，定义测量结果结构体和算法接口
*	算法说明（与 health.c 重写版一致）:
*	  - 心率：红外 PPG 5 点局部峰 + RR 中值，BPM=60*采样率/median_rr
*	  - 血氧：R 比值法，可选线性/二次
*	  - 血压：经验式 SBP/DBP 与心率相关（非医疗级）
*	  - 血糖：无传感器不估算，bs_valid 恒为 false，界面可显示 --
*	  - 体温/湿度：AHT20 传感器直接读取
*********************************************************************************************************
*/
#ifndef __HEALTH_H
#define __HEALTH_H

#include <stdint.h>   /* 心率、缓冲尺寸等 */
#include <stdbool.h>  /* valid 标志与 measuring */

/* PPG 环形缓冲深度：6s@100Hz。4 秒在 60 BPM 只有 4 拍，漏检一拍就会
 * 把心率算成 50 或 133；6 秒有 6 拍，中位数抗一次漏检/多检。多占约 6.4KB RAM。 */
#define PPG_BUF_SIZE 600
/* 实时测量时每攒够这么多新样本就重算一次，避免必须等满整个环形缓冲 */
/* 实时分析节奏（采样点）：100sps → 40 = 每 0.4 秒算一次。
 * 原来 60（0.6s），配合 5 帧中值环 → 显示值比真实心率晚约 1.5 秒。
 * 改成 40 后每帧只晚 0.4 秒，屏幕上的数字跟得更紧。 */
#define PPG_LIVE_CALC_STRIDE 40
/* PPG 至少累计到这个长度再开始尝试计算（约 1.2s@100Hz，加快首次出结果） */
#define PPG_MIN_ANALYSIS_SAMPLES 120

/* 健康测量数据结构体（全局共享） */
typedef struct {
    int heart_rate;       /* 心率（BPM） */
    int spo2;             /* 血氧饱和度（%） */
    int systolic_bp;      /* 收缩压（mmHg） */
    int diastolic_bp;     /* 舒张压（mmHg） */
    float blood_sugar;    /* 血糖（mmol/L） */
    float body_temp;      /* 体温（°C） */
    float humidity;       /* 相对湿度（%RH，AHT20） */
    bool hr_valid;        /* 心率数据是否有效 */
    bool spo2_valid;      /* 血氧数据是否有效 */
    bool bp_valid;        /* 血压数据是否有效 */
    bool bs_valid;        /* 血糖数据是否有效 */
    bool temp_valid;      /* 体温数据是否有效 */
    bool hum_valid;       /* 湿度数据是否有效 */
    bool measuring;       /* 是否正在测量中（传感器任务检查此标志） */
    bool auto_measuring;  /* 自动检测（每 15 分钟一次）正在进行中 */
    bool auto_result;     /* 自动检测刚测出的结果：心率/血氧页可一直显示，直到手动开始/停止 */
    int display_progress;  /* 测量页倒计时剩余秒数 10~0，0 表示未测或已结束 */
    uint32_t heart_rate_time;  /* 最后一次有效心率的 Unix 秒（0=从未测过），UI 显示"X 分钟前" */
    uint32_t spo2_time;        /* 最后一次有效血氧的 Unix 秒 */
    bool meas_hr_seen;         /* 本轮测量是否已经出过心率：false 时 UI 显示"加载中" */
    bool meas_spo2_seen;       /* 本轮测量是否已经出过血氧 */
    uint32_t hr_seq;           /* 实时心率每更新一次 +1：界面用它判断"这次是不是新结果" */
    uint32_t spo2_seq;         /* 实时血氧每更新一次 +1 */
} HealthData;

extern HealthData g_health;   /* 全局健康数据实例 */

uint32_t Health_GetStepsToday(void);             /* 今日步数（lcd_demo 写入） */
void Health_SetStepsToday(uint32_t steps);
void Health_StepsAddDelta(uint32_t delta);   /* MPU 计数器增量累加（跨重启不丢、按需落 flash） */
void Health_StepsTick(void);                 /* 每秒调一次：处理跨天清零 */

/* 逐日步数历史：跨天清零时把前一天的值存下来，环形保留最近 8 天，写 NVS。
 * 日期格式 YYYYMMDD，与 NVS 里的 date 键一致。 */
#define STEPS_HISTORY_MAX 8
typedef struct {
    uint32_t date;    /* YYYYMMDD */
    uint32_t steps;   /* 当天累计步数 */
} StepsDayRecord;

/** 取历史记录，按日期从新到旧排列；返回实际条数（0~max）。不含"今天"，今天由 UI 自己补。 */
int Health_GetStepsHistory(StepsDayRecord *out, int max);
int Health_GetPpgCount(void);                    /* 环形缓冲内有效样本计数 */
int Health_GetDisplayProgress(void);             /* 测量页倒计时秒数等，供 UI */
bool Health_IsNoContact(void);                  /* 连续几次判"没信号"(未佩戴/未贴紧)，供手动测量弹窗提醒 */
void Health_ClearResults(void);                 /* 可选：清空全部历史读数（当前流程不调用，仅留给"清除数据"类功能） */
void Health_ClearPpgBuffer(void);               /* 只清 PPG 窗口（自动增益换档后用），不动测量状态和显示读数 */
void Health_SaveLastVital(void);                /* 把最后有效心率/血氧 + 时间写 NVS（值没变则跳过） */
void Health_SetHrSmooth(int v);                 /* 心率显示平滑强度 70~95（对应 alpha 0.70~0.95），存 NVS，网页可调 */
int  Health_GetHrSmooth(void);                  /* 当前平滑强度，上报给网页确认 */
void Health_SetContactDc(int v);                /* 佩戴灵敏度：绿光 DC 门槛 1000~4000（越低越容易判"戴上"），存 NVS */
int  Health_GetContactDc(void);
void Health_SetHrMax(int v);                    /* 心率测量上限 100~180 BPM，超出丢弃（防假高值），存 NVS */
int  Health_GetHrMax(void);
void Health_SetHrMin(int v);                    /* 心率测量下限 30~100 BPM，低于丢弃（防漏拍算成一半），存 NVS */
int  Health_GetHrMin(void);

void Health_Init(void);                          /* 清零 g_health 与 PPG 缓冲 */
/* 测量目标：心率/血氧分开测。同一段 PPG 两个都能算，但只认定/保留目标那一个。
 * 心率 10 秒、血氧 20 秒（血氧对静止要求更高）。 */
typedef enum {
    MEAS_TARGET_HR = 0,
    MEAS_TARGET_SPO2 = 1,
} MeasTarget;

void Health_SetMeasTarget(MeasTarget t);
MeasTarget Health_GetMeasTarget(void);

void Health_FeedPPG(uint32_t red, uint32_t ir, uint32_t green);  /* 每样本入环，驱动心率/血氧算法（green 仅 MAX30101） */
void Health_CalcHrSpo2(void);                    /* 峰检测+RR 中值算 BPM，置 hr/spo2_valid */
void Health_CalcHrSpo2Live(void);                /* 同样算法但不置 valid，测量过程实时显示 */
/* 最近几次实时结果是否稳定（心率极差≤5、血氧极差≤2）：测量页据此提前收尾 */
void Health_EstimateBP(void);                    /* 由心率经验式估 SBP/DBP，置 bp_valid */
void Health_EstimateBPLive(void);
void Health_EstimateBS(void);                    /* 血糖占位/估算，置 bs_valid */
void Health_EstimateBSLive(void);
void Health_MeasureTemperature(void);            /* AHT20 读温度+湿度（阻塞约 100ms），写 body_temp/humidity */
void Health_Reset(void);                         /* 清空缓冲与测量状态 */

#endif
