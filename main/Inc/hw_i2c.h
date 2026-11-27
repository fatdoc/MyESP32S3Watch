#ifndef __HW_I2C_H__
#define __HW_I2C_H__

/*
 * 工程内唯一 I2C 总线抽象层（ESP-IDF 硬件 I2C）。
 * CST816 / MAX30102 / MPU6050 / AHT20 等外设只应通过本头文件声明的 HW_I2C_* 访问总线，
 * 勿在业务代码中直接调用 i2c_driver_*，避免与多任务并发冲突。
 */

#include <stdint.h>      /* 7 位地址、寄存器字节 */
#include <stddef.h>      /* size_t 连续读写长度 */
#include <stdbool.h>     /* Probe 返回值 */
#include "esp_err.h"     /* esp_err_t */
#include "driver/i2c.h"  /* I2C_NUM / 主机 API */

/* 硬件 I2C：全工程唯一主机；引脚/速率以原理图与布线为准，详见 AI_Read.md */
#define HW_I2C_NUM              I2C_NUM_0   /* 换 I2C 控制器时修改 */
#define HW_I2C_SCL_IO           4           /* SCL GPIO；与板级不一致必改 */
#define HW_I2C_SDA_IO           5           /* SDA GPIO */
#define HW_I2C_FREQ_HZ          100000      /* 100kHz；干扰大时可试 50k，从机支持可试 400k 需全器件验证 */

/* 7 位从机地址（与各驱动内 MPU6050_ADDR 等保持一致） */
#define CST816_ADDR             0x15
#define AHT20_ADDR              0x38
#define MAX30102_ADDR           0x57
#define MPU6050_ADDR            0x68

esp_err_t HW_I2C_Init(void); /* 安装 I2C 主机驱动，可重复调用短路 */
esp_err_t HW_I2C_WriteReg(uint8_t dev_addr, uint8_t reg_addr, uint8_t data);
esp_err_t HW_I2C_ReadReg(uint8_t dev_addr, uint8_t reg_addr, uint8_t *data);
esp_err_t HW_I2C_ReadRegs(uint8_t dev_addr, uint8_t reg_addr, uint8_t *data, size_t len);
esp_err_t HW_I2C_WriteRegs(uint8_t dev_addr, uint8_t reg_addr, const uint8_t *data, size_t len);
esp_err_t HW_I2C_ReadRaw(uint8_t dev_addr, uint8_t *data, size_t len);              /* 无寄存器地址直接读（AHT20 用） */
esp_err_t HW_I2C_WriteRaw(uint8_t dev_addr, const uint8_t *data, size_t len);       /* 无寄存器地址直接写（AHT20 用） */
bool HW_I2C_ProbeDevice(uint8_t dev_addr); /* 发写地址测 ACK */

#endif
