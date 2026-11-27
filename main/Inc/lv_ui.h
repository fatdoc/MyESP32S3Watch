/*
 * LVGL 界面：与 ui.c 页面状态、health 数据同步。
 */
#ifndef LV_UI_H
#define LV_UI_H

#include <stdbool.h>  /* need_full 等布尔参数 */
#include <stdint.h>   /* uint32_t 睡眠分钟数 */
#include "ui.h"       /* PageID、MeasState */

void lv_ui_init(void);  /* 创建各页 LVGL 对象 */
void lv_ui_on_page_changed(PageID page);  /* 切页时加载对应 screen */
void lv_ui_refresh_all(PageID page, MeasState meas, bool need_full, bool need_meas_partial);  /* 同步 health/设置到控件 */
void lv_ui_handle_gesture(uint8_t gesture);  /* CST816 手势寄存器方向 -> GUI Guider 切屏（真机滑动导航） */
void lv_ui_goto_home(void);                  /* 物理按键1：任意界面回主页 */
bool lv_ui_toggle_display(void);             /* 物理按键2：息屏/亮屏，返回 true 表示已点亮 */
void lv_ui_confirm_long_press(void);         /* 物理按键1长按：小电视里弹出“是否退出小电视” */
void lv_ui_palm_cover(void);                 /* 按住屏幕不动：息屏（和“触摸亮屏”同一个开关控制） */
void lv_ui_prompt_sleep_mode(void);          /* 物理按键2长按：弹出“是否进入睡眠模式”确认框 */
void lv_ui_force_screen_on(void);            /* 电源模块退出睡眠模式时调用：无条件点亮并恢复亮度 */
void lv_ui_raise_wake_check(int ax, int ay, int az);  /* 抬腕亮屏：自动息屏时由重力方向变化唤醒 */
uint32_t lv_ui_get_sleep_minutes_today(void);         /* 今日睡眠时长（分钟），供云端上报 */
bool lv_ui_sleep_timer_running(void);                 /* 睡眠页秒表是否在计时：深睡统计的前置条件 */
void lv_ui_set_auto_blank_sec(int sec);               /* 网页下发自动息屏时长（5~120 秒，存 NVS） */
int  lv_ui_get_auto_blank_sec(void);                  /* 当前自动息屏时长（秒） */
float lv_ui_get_sleep_thr_hours(void);                /* 睡眠充足阈值（小时），设置页里设，网页按它判断睡眠是否不足 */
void lv_ui_set_touch_wake(bool on);                   /* 触摸亮屏开关（网页可改，存 NVS） */
bool lv_ui_get_touch_wake(void);
void lv_ui_show_message(const char *text);            /* 网页文字消息：亮屏并在当前界面弹出可滑动窗口 */

/* ---- 文字 + 图片消息（手机网页连同一 WiFi 直接 POST 过来） ----
 * 图片固定 160×90 RGB565（28800 字节），每次传输大小一致，省得算尺寸。
 * 流程：lv_ui_msg_image_back() 拿后台缓冲 → HTTP 把裸数据写进去 → lv_ui_show_message_image()
 * 提交（交换前后台 + 弹窗），文字在上、图片在下，弹窗内可上下滑动。 */
#define LV_MSG_IMG_W     160
#define LV_MSG_IMG_H     90
#define LV_MSG_IMG_BYTES (LV_MSG_IMG_W * LV_MSG_IMG_H * 2)

uint8_t *lv_ui_msg_image_back(int *out_bytes);        /* 后台缓冲（PSRAM），不够内存返回 NULL */
void lv_ui_show_message_image(const char *text);      /* 用刚写入的图片 + 文字弹窗 */

#endif
