/*
*********************************************************************************************************
*	文 件 名: buzzer.h
*	功能说明: 蜂鸣器驱动 + 健康阈值报警
*	硬件连接: 蜂鸣器正极 -> GPIO15，高电平驱动发声
*	报警规则: 测量结果超过上/下限阈值时短鸣两声提醒用户
*	阈值存储: NVS 持久化，可通过设置页面动态调整
*********************************************************************************************************
*/
#ifndef __BUZZER_H
#define __BUZZER_H

#include <stdint.h>   /* 阈值整型、Beep 毫秒 */
#include <stdbool.h>  /* Buzzer_CheckAlert 返回值 */
#include <stddef.h>   /* size_t：Buzzer_TakeAlertText */

#define BUZZER_PIN  15

/* 运行时可调阈值结构体 */
typedef struct {
    int   hr_high;        /* 心率上限 (BPM)，默认 120  */
    int   hr_low;         /* 心率下限 (BPM)，默认 50   */
    int   spo2_low;       /* 血氧下限 (%)，默认 94     */
    int   sbp_high;       /* 收缩压上限 (mmHg)，默认 140 */
    int   sbp_low;        /* 收缩压下限 (mmHg)，默认 90  */
    int   dbp_high;       /* 舒张压上限 (mmHg)，默认 90   */
    int   dbp_low;        /* 舒张压下限 (mmHg)，默认 60  */
    float temp_high;      /* 体温上限 (°C)，默认 37.3  */
    float temp_low;       /* 体温下限 (°C)，默认 35.5  */
    float bs_high;        /* 血糖上限 (mmol/L)，默认 7.8 */
    float bs_low;         /* 血糖下限 (mmol/L)，默认 3.9 */
} AlertThresholds;

extern AlertThresholds g_thresholds;

void Buzzer_Init(void);       /* LEDC PWM 配置 BUZZER_PIN */
void Buzzer_On(void);
void Buzzer_Off(void);
void Buzzer_SetTone(uint32_t freq_hz);   /* 无源蜂鸣器按指定频率发声（音乐用） */
void Buzzer_Silence(void);               /* 关闭发声（同 Buzzer_Off，语义更明确） */
void Buzzer_Beep(uint16_t ms);       /* 鸣叫 ms 毫秒 */
void Buzzer_BeepTwice(void);         /* 两声短鸣 */
void Buzzer_BeepTriple(void);        /* 三声短鸣（报警用，同步；一般走 Buzzer_CheckAlert 的异步版本） */
/* 报警范围：测心率只报心率，测血氧只报血氧，别互相串 */
typedef enum {
    BUZZER_ALERT_ALL = 0,            /* 全部指标（体温页/收尾兜底用） */
    BUZZER_ALERT_HR,                 /* 只看心率 */
    BUZZER_ALERT_SPO2,               /* 只看血氧 */
} BuzzerAlertScope;

bool Buzzer_CheckAlert(void);        /* 对比 g_health 与 g_thresholds：超标则三声 + 生成弹窗文案，返回 true */
bool Buzzer_CheckAlertFor(BuzzerAlertScope scope);  /* 只检查指定指标（测心率/血氧时用） */
void Buzzer_NoContactAlert(void);  /* 未佩戴/未贴紧：弹窗 + 响一声（60 秒去抖） */
void Buzzer_TestAlert(void);         /* 手动试听：立刻播一遍报警音（设置页“试听”用，不动阈值/不去抖） */

/* 取走最近一次报警文案（如“心率偏高 132 bpm”）。返回 true 表示有新的，
 * 取走后清标志，界面轮询到就弹窗。线程安全：只在 sensor 任务写、GUI 定时器读。 */
bool Buzzer_TakeAlertText(char *buf, size_t len);

void Alert_Init(void);               /* NVS 初始化并加载 g_thresholds */
void Alert_Save(void);               /* 将 g_thresholds 写入 NVS */

#endif
