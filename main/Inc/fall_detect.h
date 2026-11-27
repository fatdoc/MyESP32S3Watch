/*
*********************************************************************************************************
*	文 件 名: fall_detect.h
*	功能说明: 跌倒检测（MPU6050 加速度）+ 跌倒报警
*	检测思路: 自由落体（|a| 明显小于 1g）→ 落地冲击（|a| 接近/超过满量程）→ 冲击后持续静止，
*	          三段都满足才判定跌倒，避免走路、挥手甩臂误报。
*	报警方式: 蜂鸣器连续“滴滴滴”，手表弹窗提示，直到用户在手表上点“我没事”或 60 秒超时。
*	开关存储: NVS（namespace "fall"，key "en"），手机网页 /fall 接口读写，掉电保留。
*********************************************************************************************************
*/
#ifndef __FALL_DETECT_H
#define __FALL_DETECT_H

#include <stdbool.h>   /* 开关、报警状态 */
#include <stddef.h>    /* size_t：取报警文案 */

/* 初始化：从 NVS 读开关（默认开），并起一个 50Hz 的检测任务。
 * 任务内部自己等 MPU6050 就绪，不依赖 sensor_task 的初始化顺序。 */
void Fall_Init(void);

/* 跌倒报警开关（手机网页控制）。关掉时若正在报警会立刻静音并撤销弹窗。 */
bool Fall_GetEnabled(void);
void Fall_SetEnabled(bool on);

/* GUI 每 500ms 轮询：有新的跌倒事件返回 true 并带出文案（只取一次，报警声继续）。
 * 线程安全：检测任务写、GUI 定时器读，与 Buzzer_TakeAlertText 同样的用法。 */
bool Fall_TakeAlert(char *buf, size_t len);

/* 用户在手表上确认（“我没事”）：停止蜂鸣、清除报警状态。 */
void Fall_Ack(void);

/* 当前是否处于跌倒报警中（蜂鸣未停）。 */
bool Fall_IsAlarming(void);

#endif
