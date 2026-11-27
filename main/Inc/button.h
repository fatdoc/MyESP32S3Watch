/*
*********************************************************************************************************
*	文 件 名: button.h
*	功能说明: 物理按键驱动头文件，定义按键引脚和事件类型
*	硬件连接: SW1 -> IO1_KEY1 -> GND，SW2 -> IO2_KEY2 -> GND，内部上拉，按下为低
*	功能: 按键1 = 回主页（任意界面）；按键2 = 息屏/亮屏（计步不停）
*********************************************************************************************************
*/
#ifndef __BUTTON_H
#define __BUTTON_H

#include <stdint.h>   /* uint8_t 等 */

#define BTN_CONFIRM_PIN  1   /* 按键1 IO1：任意界面回主页 */
#define BTN_BACK_PIN     2   /* 按键2 IO2：息屏 / 亮屏 */
/* 极性：1=按下为低(接GND)，0=按下为高(接3.3V)；IO1无反应时请改为 0 试 */
#define BTN_ACTIVE_LOW   1

/* 按键事件枚举 */
typedef enum {
    BTN_NONE = 0,    /* 无按键事件 */
    BTN_CONFIRM,     /* 按键1按下（IO1） */
    BTN_BACK,        /* 按键2短按（IO2，松手时上报） */
    BTN_CONFIRM_LONG,/* 按键1长按（IO1 持续按下 >= 800ms） */
    BTN_BACK_LONG    /* 按键2长按（IO2 持续按下 >= 800ms）：进入睡眠模式 */
} ButtonEvent;

void Button_Init(void);              /* 按键GPIO初始化 */
ButtonEvent Button_GetEvent(void);   /* 轮询获取按键事件（含消抖） */

#endif
