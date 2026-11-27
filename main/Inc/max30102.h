/*
*********************************************************************************************************
*	文 件 名: max30102.h
*	功能说明: MAX3010x 心率血氧传感器驱动头文件（MAX30102 / MAX30101 通用）
*	硬件说明: I2C地址 0x57，中断引脚 GPIO6，与CST816共用I2C总线（GPIO5-SDA, GPIO4-SCL）
*	数据输出: 红光(RED)和红外(IR)的PPG原始ADC数据，18位有效
*	芯片兼容: MAX30101 与 MAX30102 引脚/寄存器完全兼容，Part ID 都是 0x15。
*	          两种芯片共用这个驱动，靠下面的 MAX30101_USE_GREEN 二选一：
*	           0 = MAX30102（红+红外，SpO2 模式）：心率走红外峰值检测，血氧走红/红外 R 值。
*	           1 = MAX30101（多一颗绿光）：多 LED 模式，心率走绿光，血氧仍用红/红外。
*	          两条代码路径都保留，换芯片只改这一个宏，不用删代码。
*********************************************************************************************************
*/
#ifndef __MAX30102_H
#define __MAX30102_H

#include <stdint.h>   /* FIFO 数据、寄存器地址 */
#include <stdbool.h>  /* MAX30102_IsReady */

#define MAX30102_ADDR_DEFAULT  0x57   /* 7位I2C地址（ADDR引脚接GND） */
#define MAX30102_ADDR_ALT      0x58   /* 部分模块ADDR接VDD时用此地址 */
#define MAX30102_PART_ID_VAL   0x15   /* 芯片ID正确值（MAX30101/MAX30102 都是 0x15） */

/* ---- MAX30101 绿光（手腕心率）开关 ----
 * 1 = MAX30101：多LED模式，同时读红+红外+绿，心率用绿光（手腕 SNR 更高）
 * 0 = MAX30102：SpO2 模式，只用红+红外
 * 换芯片只改这一处，只能写 0 或 1。
 */
#define MAX30101_USE_GREEN      0

#if (MAX30101_USE_GREEN != 0) && (MAX30101_USE_GREEN != 1)
#error "MAX30101_USE_GREEN 只能是 0 或 1：0=MAX30102（红+红外），1=MAX30101（绿光）"
#endif
#define MAX30102_MODE_MULTILED  0x07  /* 多LED模式（3 时隙） */
/* 时隙取值按规格书 Table 9：001=红、010=红外、011=绿（000=禁用）。
 * 注意别写成 0/1/2——那样绿光(3)永远选不中，只剩红/红外。 */
#define MAX30102_SLOT_LED1      1     /* 001 = LED1 红光 */
#define MAX30102_SLOT_LED2      2     /* 010 = LED2 红外 */
#define MAX30102_SLOT_LED3      3     /* 011 = LED3 绿光（仅 MAX30101） */
/* LED 电流（mA）运行时可调，网页下发 green_drive；0.2mA/LSB，寄存器值 = mA * 5。
 * MAX30101 下是绿光（LED3），MAX30102 下是红光+红外（LED1/LED2，两个一起变以保住 SpO2 的 R 比值）。 */

/* ---- 寄存器地址定义 ---- */
#define MAX30102_INT_STATUS1   0x00   /* 中断状态寄存器1 */
#define MAX30102_INT_STATUS2   0x01   /* 中断状态寄存器2 */
#define MAX30102_INT_ENABLE1   0x02   /* 中断使能寄存器1 */
#define MAX30102_INT_ENABLE2   0x03   /* 中断使能寄存器2 */
#define MAX30102_FIFO_WR_PTR   0x04   /* FIFO写指针 */
#define MAX30102_OVF_COUNTER   0x05   /* FIFO溢出计数器 */
#define MAX30102_FIFO_RD_PTR   0x06   /* FIFO读指针 */
#define MAX30102_FIFO_DATA     0x07   /* FIFO数据寄存器（连续读6字节） */
#define MAX30102_FIFO_CONFIG   0x08   /* FIFO配置（采样平均、FIFO满中断阈值） */
#define MAX30102_MODE_CONFIG   0x09   /* 模式配置（SpO2模式/心率模式/关机） */
#define MAX30102_SPO2_CONFIG   0x0A   /* SpO2配置（ADC量程、采样率、脉宽） */
#define MAX30102_LED1_PA       0x0C   /* LED1（红光）驱动电流 */
#define MAX30102_LED2_PA       0x0D   /* LED2（红外）驱动电流 */
#define MAX30102_LED3_PA       0x0E   /* LED3（绿光）驱动电流：仅 MAX30101 有，手腕心率用 */
#define MAX30102_PILOT_PA      0x10   /* 近距离检测LED电流 */
#define MAX30102_MULTI_LED1    0x11   /* 多LED模式时隙1/2控制 */
#define MAX30102_MULTI_LED2    0x12   /* 多LED模式时隙3/4控制 */
#define MAX30102_TEMP_INT      0x1F   /* 芯片温度整数部分 */
#define MAX30102_TEMP_FRAC     0x20   /* 芯片温度小数部分 */
#define MAX30102_TEMP_CONFIG   0x21   /* 温度测量触发 */
#define MAX30102_REV_ID        0xFE   /* 芯片版本号 */
#define MAX30102_PART_ID       0xFF   /* 芯片ID（应返回0x15） */

#define MAX30102_INT_PIN       6      /* 中断输入引脚 GPIO6 */

/* FIFO单次采样数据（红光 + 红外 + 绿光） */
typedef struct {
    uint32_t red;    /* 红光通道ADC值（18位有效） */
    uint32_t ir;     /* 红外通道ADC值（18位有效） */
    uint32_t green;  /* 绿光通道ADC值（18位有效，仅 MAX30101 多LED模式，MAX30102 时为 0） */
} MAX30102_FifoData;

/* ---- 函数声明 ---- */
void MAX30102_Init(void);                        /* 探测地址、写模式/LED/FIFO/采样率 */
uint8_t MAX30102_GetPartID(void);                /* Part ID，期望 MAX30102_PART_ID_VAL */
void MAX30102_ReadFifo(MAX30102_FifoData *data); /* 从 FIFO 读 1 组 red+ir（6 字节） */
uint8_t MAX30102_GetNumSamples(void);            /* 可读样本数（字节/6） */
void MAX30102_ClearFifo(void);                   /* 复位 FIFO 指针 */
void MAX30102_StartMeasurement(void);            /* 软复位并启动 SpO2 模式采集 */
void MAX30102_SetGreenOnly(bool green_only);     /* true=只点绿光(心率)，false=只点红+红外(血氧) */
void MAX30102_SetGreenDriveMa(int ma);          /* LED 电流 5~20mA（30102=红光/红外），存 NVS，网页可调 */
void MAX30102_SetLedMaRuntime(int ma);          /* 运行时调电流：只写寄存器，不写 NVS（自动增益用） */
int  MAX30102_GetGreenDriveMa(void);
void MAX30102_Shutdown(void);                    /* MODE_CONFIG 关机位 */
void MAX30102_Wakeup(void);                      /* 清除关机 */
void MAX30102_DebugFifoStatus(void);             /* 打印 FIFO 指针与溢出，联调用 */
bool MAX30102_IsReady(void);                     /* 已检测到合法 PartID 且初始化成功 */

#endif
