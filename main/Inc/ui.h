/*
*********************************************************************************************************
*	文 件 名: ui.h
*	功能说明: UI界面管理头文件，定义页面枚举、测量状态和界面操作接口
*	页面结构:
*	  PAGE_MAIN     - 主页（4个功能图标卡片 + 齿轮设置图标）
*	  PAGE_HR_SPO2  - 心率/血氧测量页
*	  PAGE_BP       - 血压测量页
*	  PAGE_BS       - 血糖测量页
*	  PAGE_TEMP     - 体温测量页
*	  PAGE_SETTINGS - 报警阈值设置页（逐项编辑，保存/取消）
*	交互方式: 触摸点击图标进入、左右滑动切换页面、物理按键确认/返回
*********************************************************************************************************
*/
#ifndef __UI_H
#define __UI_H

#include <stdint.h>   /* PageID 等整型 */
#include <stddef.h>   /* size_t，设置页 snprintf 缓冲长度 */

/* 页面ID枚举 */
typedef enum {
    PAGE_MAIN = 0,    /* 主页：时间 + 今日步数 */
    PAGE_MENU,        /* 功能菜单：心率/血压/血糖/温度/设置 */
    PAGE_HR_SPO2,     /* 心率/血氧页 */
    PAGE_BP,          /* 血压页 */
    PAGE_BS,          /* 血糖页 */
    PAGE_TEMP,        /* 体温页 */
    PAGE_SETTINGS,    /* 阈值设置页 */
    PAGE_COUNT        /* 页面总数 */
} PageID;

/* 测量状态枚举 */
typedef enum {
    MEAS_IDLE = 0,    /* 空闲（等待用户开始） */
    MEAS_RUNNING,     /* 测量中（传感器正在采集） */
    MEAS_DONE         /* 测量完成（结果已就绪） */
} MeasState;

void UI_Init(void);
void UI_SetPage(PageID page);
/** 供 LVGL 按钮回调使用：勿在事件内直接 SetPage/lv_scr_load，应请求后在主循环里处理 */
void UI_RequestSetPage(PageID page);
void UI_ProcessPendingNavigation(void);
PageID UI_GetPage(void);
void UI_DrawCurrentPage(void);                    /* 同步 LVGL 控件与 g_health / 设置缓冲 */
void UI_HandleTouch(uint16_t x, uint16_t y, uint8_t gesture);
void UI_HandleButton(uint8_t btn);                /* BTN_CONFIRM/BACK 路由 */
void UI_UpdateMeasurement(void);                  /* 测量中局部刷新数值区 */
MeasState UI_GetMeasState(void);
void UI_SetMeasState(MeasState state);

/* 设置页（LVGL 回调）：数值微调、翻项；Commit 仅落盘不退出，Abort 回菜单 */
void UI_SettingsFormatCurrent(char *name, size_t nlen, char *val, size_t vlen, char *unit, size_t ulen,
			      int *cur1, int *total);
void UI_SettingsNudge(int dir);
void UI_SettingsPrevItem(void);
void UI_SettingsNextItem(void);
void UI_SettingsCommit(void);
void UI_SettingsAbort(void);

#endif
