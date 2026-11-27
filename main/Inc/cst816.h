/*
 * CST816 电容触摸：坐标、手势、芯片寄存器地址（与数据手册一致）。
 * I2C 地址默认 0x15，与 hw_i2c.h 中 CST816_ADDR 一致；换屏时核对 RST/INT 引脚。
 */
#ifndef __CST816_H
#define __CST816_H

#include <stdint.h>        /* 坐标与寄存器字节 */
#include "driver/gpio.h"   /* gpio_set_level，RST/INT 引脚 */

#define TOUCH_RST_PIN    47    /* 触摸芯片复位；与 LCD_RES 交换，原 9，已与 LCD 复位分离 */
#define TOUCH_INT_PIN    21    /* 中断（本工程部分流程为轮询寄存器） */
/* Function macros */
#define TOUCH_RST_0      gpio_set_level(TOUCH_RST_PIN,0)
#define TOUCH_RST_1      gpio_set_level(TOUCH_RST_PIN,1)
/* 以下寄存器偏移与 CST816 数据手册一致；连续地址不逐条注释 */
#define Device_Addr 0x15
#define GestureID 0x01
#define FingerNum 0x02
#define XposH 0x03
#define XposL 0x04
#define YposH 0x05
#define YposL 0x06
#define ChipID 0xA7
#define SleepMode 0xE5
#define MotionMask 0xEC
#define IrqPluseWidth 0xED
#define NorScanPer 0xEE
#define MotionSlAngle 0xEF
#define LpAutoWakeTime 0xF4
#define LpScanTH 0xF5
#define LpScanWin 0xF6
#define LpScanFreq 0xF7
#define LpScanIdac 0xF8
#define AutoSleepTime 0xF9
#define IrqCtl 0xFA
#define AutoReset 0xFB
#define LongPressTime 0xFC
#define IOCtl 0xFD
#define DisAutoSleep 0xFE
typedef struct
{
	unsigned int X_Pos;
	unsigned int Y_Pos;
} CST816_Info;
typedef enum
{
	NOGESTURE = 0x00,
	DOWNGLIDE = 0x01,
	UPGLIDE = 0x02,
	LEFTGLIDE = 0x03,
	RIGHTGLIDE = 0x04,
	CLICK = 0x05,
	DOUBLECLICK = 0x0B,
	LONGPRESS = 0x0C,
} GestureID_TypeDef;
typedef enum
{
	M_DISABLE = 0x00,
	EnConLR = 0x01,
	EnConUD = 0x02,
	EnDClick = 0x03,
	M_ALLENABLE = 0x07,
} MotionMask_TypeDef;
typedef enum
{
	OnceWLP = 0x00,
	EnMotion = 0x10,
	EnChange = 0x20,
	EnTouch = 0x40,
	EnTest = 0x80,
} IrqCtl_TypeDef;

extern CST816_Info CST816_Instance;

void CST816_GPIO_Init(void);                    /* RST/INT GPIO 配置 */
void CST816_RESET(void);                        /* 硬件复位时序 */
void CST816_Init(void);                         /* 复位、读 ChipID、写基本寄存器 */
void CST816_Get_XY_AXIS(void);                  /* 读坐标寄存器写入 CST816_Instance */
uint8_t CST816_Get_ChipID(void);                /* 读 ChipID 寄存器 */
uint8_t CST816_Get_FingerNum(void);             /* 触点个数寄存器 */
void CST816_WriteReg(uint8_t addr, uint8_t dat); /* I2C 单字节写 */
uint8_t CST816_ReadReg(uint8_t addr);           /* I2C 单字节读 */
void CST816_Config_MotionMask(uint8_t mask_mode);       /* MotionMask 寄存器 */
void CST816_Config_AutoSleepTime(uint8_t sleep_time);   /* 自动休眠时间 */
void CST816_Config_MotionSlAngle(uint8_t x_right_y_up_angle); /* 滑动角参数 */
void CST816_Config_NorScanPer(uint8_t scan_period);     /* 正常扫描周期 */
void CST816_Config_IrqPluseWidth(uint8_t pulse_width);  /* 中断脉宽 */
void CST816_Config_LpScanTH(uint8_t lp_scan_th);        /* 低功耗扫描门限 */
void CST816_Wakeup(void);                       /* 禁止自动睡眠 */
void CST816_Sleep(void);                        /* 进入睡眠寄存器值 */
void CST816_DebugDump(void);                    /* 调试：打印 FingerNum/GestureID 原始值 */

#endif
