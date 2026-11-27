/*
 * 可穿戴端人机交互与采集总控入口。
 *
 * LCD_DEMO()：
 *   初始化外设与健康/上云模块；显示开机动画；创建 sensor_task；
 *   主循环内轮询触摸/按键、刷新 UI、调用 MPU6050_GetSteps 并 Health_SetStepsToday。
 * sensor_task：测量态下跑 MAX30102/AHT20 与 PPG 算法（详见 lcd_demo.c）。
 * 测量时长等宏见 lcd_demo.c 顶部；调参说明见 AI_Read.md。
 */
#ifndef __LCD_DEMO_H
#define __LCD_DEMO_H

/** 上电主流程：外设初始化、开机动画、sensor_task、UI 主循环 */
void LCD_DEMO(void);

#endif
