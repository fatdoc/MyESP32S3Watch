/*
*********************************************************************************************************
*	文 件 名: battery.h
*	功能说明: 电池电量检测头文件，通过ADC采集电池电压并转换为百分比
*	硬件连接: 电池电压经分压电阻后接入 GPIO7（ADC1_CH6）
*	分压电路: 锂电池+ -- 200K -- ADC(GPIO7) -- 100K -- GND
*	分压比例: ADC电压 = 电池电压 × 100/(200+100) = 电池电压/3，即分压比 = 3
*	          例：电池4.2V -> ADC约1.4V，电池3.0V -> ADC约1.0V
*	电量映射: 锂电池放电曲线非线性，采用电压-电量查表+分段线性插值
*********************************************************************************************************
*/
#ifndef __BATTERY_H
#define __BATTERY_H

#include <stdint.h>   /* 电压 mV、百分比 uint8_t */

#define BATTERY_ADC_PIN       7      /* ADC采集引脚 GPIO7 */
/* 分压电路：VBAT -- R8 200K -- ADC(GPIO7) -- R11 100K -- GND（C10 100nF 并联到地）
 * 分压比 = (200K + 100K) / 100K = 3，即 ADC 端电压 = 电池电压 / 3
 * 例：电池 3.92V -> ADC 约 1.31V */
#define BATTERY_DIVIDER_RATIO 3.0f
/* 一点校准：万用表实测电池 4.05V 时本机换算只有 4.00V（电阻公差 + ADC 高阻输入误差），
 * 按 4.05/4.00 ≈ 1.012 补偿。换板/换电池后按「实测电压 / 本机读数」重算这个系数即可 */
#define BATTERY_CAL_FACTOR    1.012f
#define BATTERY_FULL_MV       4200   /* 满电电压（mV） */
#define BATTERY_EMPTY_MV      3000   /* 空电电压（mV） */

void Battery_Init(void);             /* ADC1 单次采样 + 曲线校准 */
uint32_t Battery_GetVoltageMV(void); /* 分压还原后的电池端电压 mV（内部已低通，抑显示抖动） */
uint8_t Battery_GetPercent(void);    /* 由平滑电压查表+插值 0~100% */

#endif
