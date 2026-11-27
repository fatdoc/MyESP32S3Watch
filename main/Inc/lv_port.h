/*
 * LVGL 与 CST816 / RGB565 SPI 屏的移植入口。
 */
#ifndef LV_PORT_H
#define LV_PORT_H

/** 与 LCD_DEMO 主循环一致：LVGL tick、vTaskDelay、indev 读触摸周期（ms） */
#define LV_PORT_TICK_MS 4

void lv_port_init(void);

#endif
