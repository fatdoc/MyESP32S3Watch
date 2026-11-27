/*
 * UI：页面状态机、物理键路由、设置项数据与阈值落盘；界面绘制由 LVGL（lv_ui_guider.c）负责。
 * 触摸点击走 LVGL indev；左右滑动仍由 UI_HandleTouch 处理（测量页切页、设置页切项）。
 */
#include "Inc/ui.h"       /* 本模块对外接口 */
#include "Inc/lv_ui.h"    /* LVGL 界面刷新与页面回调 */
#include "Inc/health.h"   /* 测量状态与健康数据结构 */
#include "Inc/button.h"   /* 物理按键枚举 */
#include "Inc/buzzer.h"   /* 蜂鸣器接口 */
#include "Inc/cst816.h"   /* 触摸手势（左右滑等） */
#include <stdio.h>   /* snprintf 等（设置页格式化） */
#include <string.h>  /* memcpy、strcmp */
#include <time.h>    /* 若扩展时钟显示 */

/* ---- 页面状态 ---- */
static PageID s_page = PAGE_MAIN;  /* 当前显示的页面 */
/** LVGL 事件里只写入，主循环在 lv_timer_handler 之后调用 UI_ProcessPendingNavigation */
static PageID s_nav_pending = PAGE_COUNT;  /* 待切换的目标页，PAGE_COUNT 表示无待处理 */
static MeasState s_meas_state = MEAS_IDLE; /* 测量子状态：空闲/运行/完成等 */
static bool s_need_redraw = true;          /* 下一帧是否需要整页刷新 LVGL */
static bool s_need_partial_meas = false;   /* 保留：与 lv_ui_refresh_all 兼容 */
static PageID s_last_page = PAGE_COUNT;    /* 上一帧页面，用于检测切换 */

/* ============================ 设置页面状态 ============================ */

#define SETTING_COUNT 11  /* 可编辑阈值项个数 */

static int  s_edit_idx = 0;               /* 当前编辑项索引 */
static float s_edit_values[SETTING_COUNT]; /* 编辑中的临时值，保存时写回 g_thresholds */

typedef struct {
    const char *label;   /* 设置项显示名 */
    const char *unit;    /* 单位字符串 */
    float min_val;       /* 可调下限 */
    float max_val;       /* 可调上限 */
    float step;          /* 每次加减步进 */
    bool  is_int;        /* true 则格式化为整数 */
} SettingMeta;

/* 各阈值项的元数据：标签、单位、范围、步进、是否按整数显示 */
static const SettingMeta s_meta[SETTING_COUNT] = {
    { "HR Upper",    "BPM",     90,  180,  1,   true  },
    { "HR Lower",    "BPM",     40,   80,  1,   true  },
    { "SpO2 Lower",  "%",       88,   96,  1,   true  },
    { "SBP Upper",   "mmHg",   110,  180,  5,   true  },
    { "SBP Lower",   "mmHg",    70,  110,  5,   true  },
    { "DBP Upper",   "mmHg",    65,  110,  5,   true  },
    { "DBP Lower",   "mmHg",    40,   80,  5,   true  },
    { "Temp Upper",  "C",     36.5, 39.5,  0.1, false },
    { "Temp Lower",  "C",     33.0, 34.0,  0.1, false },
    { "BS Upper",    "mmol/L",  5.6, 11.1, 0.1, false },
    { "BS Lower",    "mmol/L",  3.0,  5.5, 0.1, false },
};

/** 将 g_thresholds 拷入设置页编辑缓冲 s_edit_values */
static void settings_load_from_thresholds(void)
{
    /* 按与 s_meta 相同顺序，从全局阈值加载到编辑数组 */
    s_edit_values[0]  = (float)g_thresholds.hr_high;
    s_edit_values[1]  = (float)g_thresholds.hr_low;
    s_edit_values[2]  = (float)g_thresholds.spo2_low;
    s_edit_values[3]  = (float)g_thresholds.sbp_high;
    s_edit_values[4]  = (float)g_thresholds.sbp_low;
    s_edit_values[5]  = (float)g_thresholds.dbp_high;
    s_edit_values[6]  = (float)g_thresholds.dbp_low;
    s_edit_values[7]  = g_thresholds.temp_high;
    s_edit_values[8]  = g_thresholds.temp_low;
    s_edit_values[9]  = g_thresholds.bs_high;
    s_edit_values[10] = g_thresholds.bs_low;
}

/** s_edit_values 写回 g_thresholds 并 NVS 保存 */
static void settings_save_to_thresholds(void)
{
    /* 写回全局阈值并持久化（整数项强制转 int） */
    g_thresholds.hr_high   = (int)s_edit_values[0];
    g_thresholds.hr_low    = (int)s_edit_values[1];
    g_thresholds.spo2_low  = (int)s_edit_values[2];
    g_thresholds.sbp_high  = (int)s_edit_values[3];
    g_thresholds.sbp_low   = (int)s_edit_values[4];
    g_thresholds.dbp_high  = (int)s_edit_values[5];
    g_thresholds.dbp_low   = (int)s_edit_values[6];
    g_thresholds.temp_high = s_edit_values[7];
    g_thresholds.temp_low  = s_edit_values[8];
    g_thresholds.bs_high   = s_edit_values[9];
    g_thresholds.bs_low    = s_edit_values[10];
    Alert_Save();  /* 阈值写入 NVS */
}

/* ============================ 公共接口 ============================ */

/** 默认主页、清重绘标志 */
void UI_Init(void)
{
    s_page = PAGE_MAIN;           /* 回到主界面 */
    s_meas_state = MEAS_IDLE;     /* 非测量状态 */
    s_need_redraw = true;         /* 首帧需要绘制 */
    s_last_page = PAGE_COUNT;     /* 无“上一页”可比 */
}

/** 切换页面；测量页会 Health_Reset 并启动 measuring；设置页加载阈值 */
void UI_SetPage(PageID page)
{
    if (page >= PAGE_COUNT) return;  /* 非法页号直接忽略 */

    /* 目标页是否为四类测量页之一 */
    bool is_meas_page = (page == PAGE_HR_SPO2 || page == PAGE_BP || page == PAGE_BS || page == PAGE_TEMP);
    /* 当前页（切换前）是否测量页，用于退出时清理 */
    bool was_meas_page = (s_page == PAGE_HR_SPO2 || s_page == PAGE_BP || s_page == PAGE_BS || s_page == PAGE_TEMP);

    if (is_meas_page) {
        /* 进入测量页：清除旧数据并自动开始测量 */
        Health_Reset();
        s_meas_state = MEAS_RUNNING;
        g_health.measuring = true;
    } else {
        if (was_meas_page) {
            /* 退出测量页：清除测量结果，仅退出时才清除 */
            Health_Reset();
        }
        s_meas_state = MEAS_IDLE;
        if (page == PAGE_SETTINGS) {
            s_edit_idx = 0;  /* 从第一项开始编辑 */
            settings_load_from_thresholds();
        }
    }

    s_page = page;           /* 提交当前页 */
    s_need_redraw = true;    /* 新页面需刷新 */
    lv_ui_on_page_changed(s_page);  /* 通知 LVGL 层 */
}

void UI_RequestSetPage(PageID page)
{
    if (page >= PAGE_COUNT)
        return;              /* 非法目标 */
    s_nav_pending = page;      /* 延迟到主循环再切换，避免在 LVGL 回调里重入 */
}

void UI_ProcessPendingNavigation(void)
{
    if (s_nav_pending >= PAGE_COUNT)
        return;              /* 无待处理导航 */
    PageID p = s_nav_pending;
    s_nav_pending = PAGE_COUNT;  /* 清空挂起 */
    UI_SetPage(p);           /* 执行实际切页 */
}

/** 当前页面 / 测量状态 / 由 sensor_task 更新测量子状态 */
PageID UI_GetPage(void) { return s_page; }
MeasState UI_GetMeasState(void) { return s_meas_state; }
void UI_SetMeasState(MeasState state) { s_meas_state = state; }

/* ============================ LVGL 同步 ============================ */

void UI_DrawCurrentPage(void)
{
    lv_ui_refresh_all(s_page, s_meas_state, s_need_redraw, s_need_partial_meas);  /* 刷新 LVGL 控件 */
    s_need_redraw = false;
    s_need_partial_meas = false;
    s_last_page = s_page;    /* 记录本帧页面 */
}

/** 每帧先于 UI_DrawCurrentPage 调用；动态刷新已由 lv_ui_refresh_all 在 Draw 中完成 */
void UI_UpdateMeasurement(void) { }

/* ============================ 设置页触摸辅助 ============================ */

/** dir=±1 按步进调整当前项，钳位 min/max */
static void settings_adjust(int dir)
{
    const SettingMeta *m = &s_meta[s_edit_idx];  /* 当前项元数据 */
    float v = s_edit_values[s_edit_idx] + dir * m->step;  /* 按步进加减 */

    /* 浮点精度修正（保留一位小数时的四舍五入） */
    if (!m->is_int)
        v = (int)(v * 10.0f + (v > 0 ? 0.5f : -0.5f)) / 10.0f;

    if (v < m->min_val) v = m->min_val;  /* 钳位到合法区间 */
    if (v > m->max_val) v = m->max_val;
    s_edit_values[s_edit_idx] = v;
    s_need_redraw = true;
    if (s_page == PAGE_SETTINGS)
        lv_ui_refresh_all(s_page, s_meas_state, true, false);  /* 立即刷新设置页显示 */
}

/** 上一设置项（环形） */
static void settings_prev_item(void)
{
    s_edit_idx = (s_edit_idx + SETTING_COUNT - 1) % SETTING_COUNT;  /* 环形减一 */
    s_need_redraw = true;
    if (s_page == PAGE_SETTINGS)
        lv_ui_refresh_all(s_page, s_meas_state, true, false);
}

/** 下一设置项（与上一项逻辑对称，仅索引方向不同，不重复注释刷新分支） */
static void settings_next_item(void)
{
    s_edit_idx = (s_edit_idx + 1) % SETTING_COUNT;
    s_need_redraw = true;
    if (s_page == PAGE_SETTINGS)
        lv_ui_refresh_all(s_page, s_meas_state, true, false);
}

void UI_SettingsFormatCurrent(char *name, size_t nlen, char *val, size_t vlen, char *unit, size_t ulen,
                              int *cur1, int *total)
{
    const SettingMeta *m = &s_meta[s_edit_idx];
    if (name && nlen)
        snprintf(name, nlen, "%s", m->label);  /* 复制标签名 */
    if (m->is_int) {
        if (val && vlen)
            snprintf(val, vlen, "%d", (int)s_edit_values[s_edit_idx]);
    } else {
        if (val && vlen)
            snprintf(val, vlen, "%.1f", (double)s_edit_values[s_edit_idx]);  /* 浮点一项小数 */
    }
    if (unit && ulen)
        snprintf(unit, ulen, "%s", m->unit);
    if (cur1)
        *cur1 = s_edit_idx + 1;   /* 1-based 当前项序号 */
    if (total)
        *total = SETTING_COUNT;   /* 总项数 */
}

void UI_SettingsNudge(int dir)
{
    if (dir == 0)
        return;
    settings_adjust(dir > 0 ? 1 : -1);  /* 映射到 ±1 步进 */
}

void UI_SettingsPrevItem(void)
{
    settings_prev_item();  /* 对外封装：上一设置项 */
}

void UI_SettingsNextItem(void)
{
    settings_next_item();
}

void UI_SettingsCommit(void)
{
    settings_save_to_thresholds();
    settings_load_from_thresholds();  /* 保存后回读纠偏后的阈值，保证界面显示与实际一致 */
    s_need_redraw = true;
    /* 保存后留在设置页，由用户自行返回/取消退出 */
}

void UI_SettingsAbort(void)
{
    UI_RequestSetPage(PAGE_MENU);  /* 放弃编辑，回菜单 */
}

/* ============================ 触摸处理 ============================ */

/** 点击由 LVGL 处理；左右滑：测量页切页、设置页切换阈值项（± 仅按钮调数值） */
void UI_HandleTouch(uint16_t x, uint16_t y, uint8_t gesture)
{
    (void)x;  /* 滑动不依赖坐标，避免未使用告警 */
    (void)y;
    if (s_page == PAGE_SETTINGS) {
        if (gesture == LEFTGLIDE)
            settings_next_item();   /* 左滑下一项 */
        else if (gesture == RIGHTGLIDE)
            settings_prev_item();
        return;
    }
    if (s_page >= PAGE_HR_SPO2 && s_page <= PAGE_TEMP) {
        if (gesture == LEFTGLIDE) {
            int next = (int)s_page + 1;  /* 测量页顺序后移 */
            if (next > PAGE_TEMP)
                next = PAGE_HR_SPO2;     /* 环形到头回到心率页 */
            UI_SetPage((PageID)next);
        } else if (gesture == RIGHTGLIDE) {
            int prev = (int)s_page - 1;
            if (prev < PAGE_HR_SPO2)
                prev = PAGE_TEMP;
            UI_SetPage((PageID)prev);
        }
    }
}

/* ============================ 按键处理 ============================ */

/** 物理键：设置页保存/返回，其它页返回层级 */
void UI_HandleButton(uint8_t btn)
{
    if (s_page == PAGE_SETTINGS) {
        if (btn == BTN_CONFIRM) {
            settings_save_to_thresholds();  /* 确认保存阈值 */
        } else if (btn == BTN_BACK) {
            UI_SetPage(PAGE_MENU);          /* 返回菜单（未走 Commit 则未强制保存，此处与确认分支对称） */
        }
        return;
    }

    if (btn == BTN_BACK) {
        if (s_page == PAGE_MENU)
            UI_SetPage(PAGE_MAIN);       /* 菜单退回主页 */
        else if (s_page != PAGE_MAIN) {
            Health_Reset();
            UI_SetPage(PAGE_MENU);       /* 子页统一回菜单 */
        }
        return;
    }

    if (btn == BTN_CONFIRM) {
        if (s_page == PAGE_MAIN) {
            UI_SetPage(PAGE_MENU);       /* 主页进菜单 */
        } else if (s_page == PAGE_MENU) {
            Health_SetMeasTarget(MEAS_TARGET_HR);   /* 菜单进入默认测心率（12 秒） */
            UI_SetPage(PAGE_HR_SPO2);               /* 菜单进入测量流程第一页 */
        }
        /* 测量页进入时已自动开始测量，无需按键触发 */
    }
}
