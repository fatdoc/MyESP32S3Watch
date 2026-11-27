/*
 * GUI Guider 导出的字体/图片 .c 使用 #include "lvgl/lvgl.h"（SquareLine 风格），
 * 而 ESP-IDF 的 lvgl 组件只有扁平的 "lvgl.h"。这里做一个桥接头，
 * 避免每次重新导出 GUI Guider 后都要批量改 20+ 个生成文件的 include。
 */
#ifndef LVGL_LVGL_H_SHIM
#define LVGL_LVGL_H_SHIM

#include <lvgl.h>

#endif