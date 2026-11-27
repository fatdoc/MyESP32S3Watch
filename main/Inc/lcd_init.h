/*
 * LCD 底层初始化与总线配置头文件
 *
 * 定义内容：
 * - 屏幕方向与分辨率
 * - SPI/GPIO 引脚映射
 * - LCD 控制信号快捷宏与初始化接口
 */
#ifndef __LCD_INIT_H
#define __LCD_INIT_H

#include <stdint.h>           /* 坐标与像素 16 位 */
#include <stdbool.h>          /* LCD_DisplaySleep 的 bool 参数 */
#include "driver/gpio.h"      /* RES/DC/CS/BLK */
#include "driver/spi_master.h" /* spi_device_handle_t */

#define USE_HORIZONTAL 0  // 0/1 竖屏，2/3 横屏

#if USE_HORIZONTAL == 0 || USE_HORIZONTAL == 1
#define LCD_W 240
#define LCD_H 284
#else
#define LCD_W 284
#define LCD_H 240
#endif

#define LCD_SPI_PORT SPI2_HOST
#define LCD_MISO_PIN -1
#define LCD_SCK_PIN 40
#define LCD_MOSI_PIN 41
#define LCD_RES_PIN 9    /* LCD 复位；按 PCB 布线需要与触摸 RST 交换，原 47 */
#define LCD_DC_PIN 38
#define LCD_CS_PIN 39
#define LCD_BLK_PIN 14   /* 背光控制（经 S8050 三极管，高电平/占空比驱动）；已从 45 迁出，避免占用 VDD_SPI strapping 脚 */


/** SPI 从设备句柄，lcd_init 创建后 lcd.c 发像素 */
extern spi_device_handle_t spi;

#define LCD_RES_Clr()  gpio_set_level(LCD_RES_PIN,0)
#define LCD_RES_Set()  gpio_set_level(LCD_RES_PIN,1)
#define LCD_DC_Clr()   gpio_set_level(LCD_DC_PIN,0)
#define LCD_DC_Set()   gpio_set_level(LCD_DC_PIN,1)

/** 背光 PWM（LEDC）初始化，初始关灯；须在 LCD_Init 内自动调用 */
void LCD_Backlight_Init(void);
/** 从 NVS 读取上次保存的亮度并应用（NVS 需已初始化，默认 70%） */
void LCD_Backlight_Load(void);
/** 把当前亮度写回 NVS */
void LCD_Backlight_Save(void);
/** 设置亮度 0~100（百分比，内部做指数映射到 8 位占空比） */
void LCD_SetBrightness(uint8_t percent);
/** 当前亮度百分比 0~100 */
uint8_t LCD_GetBrightness(void);

/** 写 16 位 RGB565 像素（大端顺序经 SPI 发出） */
void LCD_WR_DATA(uint16_t dat);
/** 设置 GRAM 窗口 [x1,x2]×[y1,y2]，随后像素顺序填充 */
void LCD_Address_Set(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);
/** 运行期切显示方向（MADCTL 0x36）：竖屏 0x00，横屏 0x60 / 0xA0（镜像不同）。
 *  小电视横屏播放时切过去，退出时切回 0x00。 */
void LCD_SetRotation(uint8_t madctl);
/** 复位、写控制器寄存器序列、开显示；须先于 lcd 绘图调用 */
void LCD_Init(void);

/** 面板休眠/唤醒：true 发 Display Off(0x28) + Sleep In(0x10)，false 发 Sleep Out(0x11)+Display On(0x29)。
 *  休眠能把面板逻辑电流从 2~4mA 压到几十 µA；代价是 GRAM 丢失，唤醒后必须整屏重绘。 */
void LCD_DisplaySleep(bool sleep);
/** 面板当前是否处于休眠（休眠期间所有绘图调用都会被丢弃） */
bool LCD_PanelIsAsleep(void);
#endif




