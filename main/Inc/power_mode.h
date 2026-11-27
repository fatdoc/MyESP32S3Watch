/*
 * 睡前低功耗模式（Sleep Mode）
 *
 * 触发：长按按键2 → 弹窗确认（见 lv_ui_prompt_sleep_mode）
 * 退出：睡眠模式下按任意键
 *
 * 进入后做的事情，按省电收益排序：
 *   1) 关 WiFi 射频            30~45mA
 *   2) CPU 降频 + light sleep  15~25mA
 *   3) 面板 Sleep In           2~4mA（背光本来就已经关了）
 *
 * 同时停掉 LVGL 刷新与传感器轮询（由 lcd_demo 主循环判断 PWR_SleepModeActive() 后跳过）。
 */
#ifndef __POWER_MODE_H
#define __POWER_MODE_H

#include <stdbool.h>

/** 进入睡眠模式：屏休眠 + 关射频 + CPU 降频/浅睡 */
void PWR_SleepModeEnter(void);
/** 退出睡眠模式：恢复射频策略、唤醒面板并整屏重绘、恢复亮度 */
void PWR_SleepModeExit(void);
/** 当前是否处于睡眠模式（主循环据此跳过 LVGL 与传感器轮询） */
bool PWR_SleepModeActive(void);

#endif
