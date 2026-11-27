/*
 * AHT20 温湿度传感器驱动（I2C 0x38，与 MAX30102 / MPU6050 共用 IO4/IO5 总线）。
 * 输出：温度 ℃、相对湿度 %RH。
 */
#ifndef __AHT20_H__
#define __AHT20_H__

#include <stdbool.h>
#include "esp_err.h"

#define AHT20_SLAVE_ADDR   0x38     /* AHT20 固定 7 位地址 */

void AHT20_Init(void);              /* 探测、读状态、必要时校准 */
bool AHT20_IsReady(void);           /* 初始化成功且当前在线 */
bool AHT20_Read(float *temp_c, float *humidity); /* 触发一次测量（阻塞约 80ms） */

#endif
