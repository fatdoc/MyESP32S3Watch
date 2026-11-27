/*
 * CST816 触摸驱动（硬件 I2C）
 */
#include <stdint.h>             /* 标准整型 */
#include "freertos/FreeRTOS.h"  /* 须先于 task.h */
#include "freertos/task.h"      /* vTaskDelay */
#include "Inc/hw_i2c.h"         /* HW_I2C_Read/Write，须在 cst816.h 前包含防宏冲突 */
#include "../Inc/lcd_init.h"    /* LCD_RES_PIN，检测与 TOUCH_RST 短路 */
#include "Inc/cst816.h"        /* 寄存器地址、手势枚举、CST816_Info */
#include "esp_log.h"           /* 日志 */

#define TOUCH_OFFSET_Y 5         /* 触摸 Y 坐标软件偏移，校准贴装 */
#define REVERSE 0                /* 1 则 XY 镜像映射到 LCD 分辨率 */

CST816_Info CST816_Instance;     /* 全局最近一次坐标 */

/** INT 上拉输入；RST 推挽输出 */
void CST816_GPIO_Init(void)
{
    gpio_config_t int_conf = {
        .pin_bit_mask = (1ULL << TOUCH_INT_PIN), /* INT 引脚位 */
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_ENABLE,       /* 空闲高 */
    };
    gpio_config(&int_conf);

    gpio_config_t rst_conf = {
        .pin_bit_mask = (1ULL << TOUCH_RST_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_DISABLE,
    };
    gpio_config(&rst_conf);
}

/** 初始化：GPIO、复位、读 ID、关自动睡、开触摸/变化 IRQ */
void CST816_Init(void)
{
#if (TOUCH_RST_PIN == LCD_RES_PIN)
    ESP_LOGW("CST816", "TOUCH_RST_PIN(%d) == LCD_RES_PIN(%d), this can reset LCD", TOUCH_RST_PIN, LCD_RES_PIN);
#endif
    CST816_GPIO_Init();
    CST816_RESET();

    uint8_t chip_id = CST816_Get_ChipID();
    ESP_LOGI("CST816", "CST816 ChipID: 0x%02X", chip_id);

    CST816_WriteReg(DisAutoSleep, 0x01);         /* 禁止自动休眠防断触 */
    CST816_WriteReg(IrqCtl, EnTouch | EnChange); /* 触摸与状态变化上报 */
    CST816_Config_MotionMask(M_ALLENABLE);       /* 启用左右/上下滑动检测（部分模组默认关闭） */

    ESP_LOGI("CST816", "CST816 初始化完成");
}

/** 读 1 字节寄存器 */
uint8_t CST816_ReadReg(uint8_t addr)
{
    uint8_t data = 0;
    HW_I2C_ReadReg(Device_Addr, addr, &data);
    return data;
}

/** 写 1 字节寄存器 */
void CST816_WriteReg(uint8_t addr, uint8_t dat)
{
    HW_I2C_WriteReg(Device_Addr, addr, dat);
}

/** 硬件复位时序：低 10ms，高 50ms */
void CST816_RESET(void)
{
    TOUCH_RST_0;
    vTaskDelay(pdMS_TO_TICKS(10));
    TOUCH_RST_1;
    vTaskDelay(pdMS_TO_TICKS(50));
}

uint8_t CST816_Get_ChipID(void)
{
    return CST816_ReadReg(ChipID);
}

uint8_t CST816_Get_FingerNum(void)
{
    return CST816_ReadReg(FingerNum);
}

/** 读 4 字节坐标寄存器，拼 12 位 X/Y，可选镜像与 Y 偏移 */
void CST816_Get_XY_AXIS(void)
{
    uint8_t data[4];
    HW_I2C_ReadRegs(Device_Addr, XposH, data, 4);

    CST816_Instance.X_Pos = ((data[0] & 0x0F) << 8) | data[1];
    CST816_Instance.Y_Pos = ((data[2] & 0x0F) << 8) | data[3];

#if REVERSE
    CST816_Instance.X_Pos = LCD_W - CST816_Instance.X_Pos;
    CST816_Instance.Y_Pos = LCD_H - CST816_Instance.Y_Pos;
#endif

    CST816_Instance.Y_Pos += TOUCH_OFFSET_Y;
}

void CST816_Config_MotionMask(uint8_t mask_mode)
{
    CST816_WriteReg(MotionMask, mask_mode);
}

void CST816_Config_AutoSleepTime(uint8_t sleep_time)
{
    CST816_WriteReg(AutoSleepTime, sleep_time);
}

void CST816_Config_MotionSlAngle(uint8_t x_right_y_up_angle)
{
    CST816_WriteReg(MotionSlAngle, x_right_y_up_angle);
}

void CST816_Config_NorScanPer(uint8_t scan_period)
{
    CST816_WriteReg(NorScanPer, scan_period);
}

void CST816_Config_IrqPluseWidth(uint8_t pulse_width)
{
    CST816_WriteReg(IrqPluseWidth, pulse_width);
}

void CST816_Config_LpScanTH(uint8_t lp_scan_th)
{
    CST816_WriteReg(LpScanTH, lp_scan_th);
}

void CST816_Wakeup(void)
{
    CST816_WriteReg(DisAutoSleep, 0x01);
}

void CST816_Sleep(void)
{
    CST816_WriteReg(SleepMode, 0x03);
}

/* 调试：打印原始触点数目与手势寄存器，用于定位「触摸是否有上报」。
 * 读取 FingerNum(0x02)/GestureID(0x01) 不含坐标，不会干扰正常数据流。 */
void CST816_DebugDump(void)
{
    uint8_t finger = CST816_ReadReg(FingerNum);
    uint8_t gest   = CST816_ReadReg(GestureID);
    ESP_LOGI("CST816", "dump finger=%u gesture=0x%02X", (unsigned)finger, (unsigned)gest);
}
