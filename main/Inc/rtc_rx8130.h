/*
 * 外部 RTC（EPSON RX8130CE）驱动：独立 I2C 总线（SCL=IO10, SDA=IO11, 地址 0x32）。
 * 用途：开机用 RTC 里的时间设置系统时间；WiFi 校时成功后再把系统时间写回 RTC。
 */
#ifndef __RTC_RX8130_H__
#define __RTC_RX8130_H__

#include <stdbool.h>
#include <time.h>

/* I2C 引脚/地址（原理图：RTC_SCL=IO10, RTC_SDA=IO11, U28 RX8130CE） */
#define RTC_I2C_NUM     1       /* 传感器总线是 I2C_NUM_0，RTC 单独用 1 */
#define RTC_SCL_IO      10
#define RTC_SDA_IO      11
#define RTC_FREQ_HZ     100000
#define RTC_I2C_ADDR    0x32    /* RX8130CE 7 位地址 */

void RTC_Init(void);          /* 初始化独立 I2C 总线并探测芯片 */
bool RTC_IsAvailable(void);   /* 芯片是否应答 */
bool RTC_SyncToSystem(void);  /* RTC 时间 → 系统时间（开机调用） */
bool RTC_SyncFromSystem(void);/* 系统时间 → RTC（WiFi 校时后调用） */

#endif
