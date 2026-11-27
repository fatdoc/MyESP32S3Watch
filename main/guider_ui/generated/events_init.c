/*
 * GUI Guider 生成的屏幕事件绑定（真机版已置空）。
 *
 * 原生成代码把 GESTURE 手势事件（左右/上下滑）绑在屏幕上切屏；真机触摸会产生 GESTURE，
 * 会与适配层 lv_ui_guider.c 的 swipe_cb（按下→松开位移）重复触发，导致“滑一下跳两页”。
 * 统一改为只由适配层导航，本文件仅保留函数占位供 setup_scr_*.c 链接调用。
 */
#include "events_init.h"
#include "lvgl.h"
#include "gui_guider.h"

void events_init_other (lv_ui *ui) { (void)ui; }
void events_init_shezhi (lv_ui *ui) { (void)ui; }
void events_init_Home (lv_ui *ui) { (void)ui; }
void events_init_wifiledk (lv_ui *ui) { (void)ui; }
void events_init_xinlv (lv_ui *ui) { (void)ui; }
void events_init_xueyang (lv_ui *ui) { (void)ui; }
void events_init_bushu (lv_ui *ui) { (void)ui; }
void events_init_sleep (lv_ui *ui) { (void)ui; }

void events_init(lv_ui *ui) { (void)ui; }