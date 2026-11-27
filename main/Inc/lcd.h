/*
 * LCD 图形与文字绘制 API（依赖 lcd_init 完成 SPI/GPIO 初始化）
 *
 * 说明：界面绘制已全部交给 LVGL（走 LCD_BlitRGB565），
 *       本层只保留开机动画与 LVGL flush 真正用到的接口。
 */
#ifndef __LCD_H
#define __LCD_H

#include "lcd_init.h"   /* SPI 句柄、LCD_W/H、LCD_WR_DATA */

/* ---------- 基础图元 ---------- */
/** 矩形区域填充单色 */
void LCD_Fill(uint16_t xsta, uint16_t ysta, uint16_t xend, uint16_t yend, uint16_t color);
/** 画单点（24 点阵中文逐点模式使用） */
void LCD_DrawPoint(uint16_t x, uint16_t y, uint16_t color);

/* ---------- 中文（24x24 点阵，见 lcdfont.h） ---------- */
/** 24×24 点阵中文显示（开机标题） */
void LCD_ShowChinese24x24(uint16_t x, uint16_t y, uint8_t *s, uint16_t fc, uint16_t bc, uint8_t sizey, uint8_t mode);

/* ---------- 图片与 LVGL 刷新 ---------- */
/** 按行显示 RGB565 原始图片缓冲；length=宽、width=高，像素按行主序，每像素高字节在前（与 LCD_WR_DATA 一致） */
void LCD_ShowPicture(uint16_t x, uint16_t y, uint16_t length, uint16_t width, const uint8_t pic[]);
/** 开机动画位图（RGB565 数据定义在 lcdfont.h，仅 lcd.c 包含该头以避免重复定义） */
#define BOOT_SPLASH_IMG_W 200
#define BOOT_SPLASH_IMG_H 200
extern const unsigned char boot_splash_rgb565[];
/** LVGL flush：将逻辑坐标窗口内的 RGB565（小端）经字节交换后写入 GRAM */
void LCD_BlitRGB565(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, const uint16_t *src);

/* RGB565 常用色；同类宏成组，不逐行重复说明 */
#define WHITE 0xFFFF
#define BLACK 0x0000
#define BLUE 0x001F
#define BRED 0XF81F
#define GRED 0XFFE0
#define GBLUE 0X07FF
#define RED 0xF800
#define MAGENTA 0xF81F
#define GREEN 0x07E0
#define CYAN 0x7FFF
#define YELLOW 0xFFE0
#define BROWN 0XBC40
#define BRRED 0XFC07
#define GRAY 0X8430
#define DARKBLUE 0X01CF
#define LIGHTBLUE 0X7D7C
#define GRAYBLUE 0X5458
#define LIGHTGREEN 0X841F
#define LGRAY 0XC618
#define LGRAYBLUE 0XA651
#define LBBLUE 0X2B12

#define LOGO_DURATION 3000
#define SCREEN_WIDTH LCD_W
#define SCREEN_HEIGHT LCD_H

#define RGB(r, g, b) (((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3))

#endif
