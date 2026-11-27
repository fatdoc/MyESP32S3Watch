/*
 * 睡眠分期：用 MPU6050 的姿态稳定性判"深度睡眠"
 *
 * 判定口径（阈值都在下面的宏里，可单独调）：
 *   1) 每秒取一次加速度，低通后得到"重力方向"，也就是当前的姿态；
 *   2) 重力方向相对基准姿态转过 > 20°，且连续 2 秒成立 → 记为一次翻身，
 *      基准姿态更新、静止计时清零；
 *   3) 连续静止满 10 分钟 → 进入深睡状态，开始累计深睡时长；
 *   4) 期间若心率相对基线偏离 > 10bpm，则标记"不平稳"5 分钟，这 5 分钟不判深睡。
 *      只有在 15 分钟内有过有效心率读数时这条才生效（夜里没测就只看姿态）。
 *
 * 为什么用重力方向而不是加速度幅值：人躺着不动时幅值≈1g 恒定，翻身时方向变但幅值几乎不变，
 * 所以只有方向能反映"翻没翻身"。
 *
 * 持久化：每 5 分钟把累计深睡秒数写一次 NVS，并在 Stop 时结算；
 * 同一天内重启（比如半夜断电）会接着上次的数继续累计，不会清零。
 */
#ifndef __SLEEP_STAGE_H
#define __SLEEP_STAGE_H

#include <stdbool.h>
#include <stdint.h>

void SLEEPSTAGE_Start(void);   /* 进入睡眠模式时调用：复位状态、从 NVS 接上今日累计 */
void SLEEPSTAGE_Stop(void);    /* 退出睡眠模式时调用：结算并写 NVS */

/** 每秒喂一次加速度原始值（±4g 量程，LSB≈8192/g） */
void SLEEPSTAGE_Tick1s(int16_t ax, int16_t ay, int16_t az);

bool     SLEEPSTAGE_IsDeep(void);       /* 当前是否处于深睡状态 */
bool     SLEEPSTAGE_IsActive(void);     /* 本次是否在统计（Start 过且未 Stop）；false 时不必采加速度 */
uint32_t SLEEPSTAGE_GetStillSec(void);  /* 距上次翻身已静止多少秒 */
uint32_t SLEEPSTAGE_GetDeepSec(void);   /* 今日累计深睡秒数 */
uint32_t SLEEPSTAGE_GetTurnCount(void); /* 今夜翻身次数（演示时很直观） */

#endif
