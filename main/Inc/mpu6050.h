/*
 * MPU6050：三轴加速度 + 三轴陀螺仪 + 片内温度。
 * 总线：经 HW_I2C_* 访问；默认 7 位地址 0x68（AD0 接 GND）。
 * 计步算法与全部 STEP_* 宏说明见 mpu6050.c 及 AI_Read.md。
 */
#ifndef __MPU6050_H
#define __MPU6050_H

#include <stdint.h>   /* int16_t、计步返回 uint32_t */
#include <stdbool.h>  /* bool：MPU6050_IsReady */

#define MPU6050_ADDR       0x68   /* 7位I2C地址（AD0=0） */
#define MPU6050_ADDR_ALT   0x69   /* AD0 接高电平时的地址（部分模块/焊接方式） */

/* ---- 寄存器地址定义 ---- */
#define MPU6050_SMPLRT_DIV   0x19   /* 采样率分频器：采样率 = 陀螺仪输出率 / (1 + DIV) */
#define MPU6050_CONFIG       0x1A   /* 数字低通滤波器(DLPF)配置 */
#define MPU6050_GYRO_CONFIG  0x1B   /* 陀螺仪量程配置 */
#define MPU6050_ACCEL_CONFIG 0x1C   /* 加速度计量程配置 */
#define MPU6050_ACCEL_XOUT_H 0x3B   /* 加速度X轴高字节（连续读14字节可获取全部数据） */
#define MPU6050_TEMP_OUT_H   0x41   /* 温度高字节 */
#define MPU6050_GYRO_XOUT_H  0x43   /* 陀螺仪X轴高字节 */
#define MPU6050_PWR_MGMT_1   0x6B   /* 电源管理寄存器1（唤醒/休眠/时钟源） */
#define MPU6050_PWR_MGMT_2   0x6C   /* 电源管理寄存器2 */
#define MPU6050_WHO_AM_I     0x75   /* 设备ID寄存器（应返回0x68） */

/* 全部传感器数据结构体 */
typedef struct {
    int16_t ax, ay, az;   /* 加速度计原始值（X/Y/Z） */
    int16_t gx, gy, gz;   /* 陀螺仪原始值（X/Y/Z） */
    float temp;            /* 芯片温度（°C，由公式 raw/340+36.53 转换） */
} MPU6050_Data;

void MPU6050_Init(void);
bool MPU6050_IsReady(void); /* 初始化探测成功后为 true；未就绪时读数为 0、不计步 */

/* 夜间监视模式：陀螺仪待机 + 采样率降到 20Hz，只留加速度计判姿态。
 * 睡眠模式下用它替代正常配置，把 MPU 从 3.9mA 压到 0.5mA 量级；
 * 退出后恢复 125Hz 全开，计步继续用陀螺门控。 */
void MPU6050_SetMonitorMode(bool on);
uint8_t MPU6050_GetID(void);
void MPU6050_ReadAccel(int16_t *ax, int16_t *ay, int16_t *az); /* 6 字节 */
void MPU6050_ReadGyro(int16_t *gx, int16_t *gy, int16_t *gz);  /* 6 字节，计步建议用 ReadAll/burst */
void MPU6050_ReadAll(MPU6050_Data *data);                      /* 加速度+温+陀螺 */
uint32_t MPU6050_GetSteps(void);                               /* 内部累计，~30ms 调一次 */

#endif
