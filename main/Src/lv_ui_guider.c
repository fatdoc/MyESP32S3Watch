/*
 * GUI Guider 生成界面的接入层（真机版）。
 *
 * 实现 main/Inc/lv_ui.h 约定的 3 个对外接口：
 *   lv_ui_init / lv_ui_on_page_changed / lv_ui_refresh_all
 * 导航由本文件 nav_to + lv_ui_handle_gesture（CST816 手势）统一驱动；生成代码的 GESTURE 切屏已置空。
 */
#include "lvgl.h"
#include "Inc/lv_ui.h"     /* PageID / MeasState */
#include "Inc/ui.h"
#include "Inc/health.h"
#include "Inc/battery.h"   /* 首页电量百分比 */
#include "Inc/lcd_init.h"  /* 背光亮度：IO14 PWM */
#include "Inc/max30102.h" /* 心率/血氧传感器开关 */
#include "Inc/buzzer.h"    /* g_thresholds / Alert_Save：预警阈值弹窗用 */
#include "Inc/iot_cloud.h" /* WiFi 扫描/连接/槽位保存：配置页真机接入 */
#include "Inc/ota_update.h" /* OneNET 远程 OTA：设置页“检查版本/升级” */
#include "Inc/cst816.h"    /* LEFTGLIDE/RIGHTGLIDE/UPGLIDE/DOWNGLIDE 手势枚举 */
#include "gui_guider.h"    /* guider_ui / setup_ui */
#include "Inc/wallpaper.h" /* 首页壁纸 + 文字颜色（网页下发） */
#include "Inc/power_mode.h" /* 睡眠模式：长按按键2 进入，退出时回来点亮屏幕 */
#include "Inc/sleep_stage.h" /* 深睡统计：显示在“深度睡眠”标签页 */
#include "Inc/tv_video.h"  /* 小电视：TV 模式（资源交接） */
#include "Inc/music.h"     /* 蜂鸣器音乐：起风了 / 晴天 */
#include "Inc/weather.h"   /* 天气：open-meteo 7 天预报 */
#include "Inc/fall_detect.h" /* 跌倒报警：弹窗 + “我没事”确认 */
#include "esp_heap_caps.h" /* 开机打印剩余内存，方便评估余量 */
#include "esp_log.h"       /* ESP_LOGI：内存快照 */
#include "widgets_init.h"  /* ta_event_cb / kb_event_cb */
#include "freertos/FreeRTOS.h"  /* 睡眠秒表按真实 tick 计时 */
#include "freertos/task.h"
#include "nvs.h"           /* 自动检测开关持久化 */
#include <stdio.h>
#include <stdlib.h>       /* atof：手动输入的血糖值解析 */
#include <math.h>         /* sqrtf：抬腕检测里算夹角 */
#include <string.h>       /* strcmp：日期/星期变化才刷新 */
#include <time.h>         /* 睡眠记录、首页时钟/日期 */

/* 用设计原字体（ZiTiQuanWeiJunHeiW22）自己取模的全字库（16px，ASCII + CJK），
 * 专门给扫描列表里的 WiFi 名、连接状态、密码框这类动态文本用；
 * GUI Guider 导出的字体是“只用到的字”的子集，中文 SSID 会变成方块。 */
LV_FONT_DECLARE(lv_font_zi16_cjk)
/* 24px 小字库：只含“加载中”三个字（设计稿 24px 字体没有这三个字形） */
LV_FONT_DECLARE(lv_font_zi24_loading)
/* 16px 4bpp 小字库：固定界面文字用的平滑版（同设计字体，避免 1bpp 全字库的锯齿感） */
LV_FONT_DECLARE(lv_font_zi16_ui)
/* 22px：只含“自动息屏”四个字，给亮度页开关用（设计字体 24px 缺这几个字形） */
LV_FONT_DECLARE(lv_font_zi22_autooff)
/* 18px：睡眠/步数弹窗专用（深睡统计、每日步数记录）。
 * 用工程根目录的 ZiTiQuanWeiJunHeiW22.ttf 重新生成，字符集固定为：
 * 0x20-0x7F + 深度睡眠动次小时分秒记录关闭月日步今数
 * 这样不依赖 GUI Guider 那份裁剪字库，缺字时会在这里暴露而不是显示成方块。 */
LV_FONT_DECLARE(lv_font_zi18_sleep)
/* 16px：只含“上报 / 已上报 / 未联网”，给“患者身体指标”页的上报按钮用 */
LV_FONT_DECLARE(lv_font_zi16_report)
/* 20px：只含“手机消息 / 关闭”，给网页文字消息弹窗用 */
LV_FONT_DECLARE(lv_font_zi20_msg)
/* 24px：只含“该起身活动了 / 关闭”，给久坐提醒大号弹窗用 */
LV_FONT_DECLARE(lv_font_zi24_alarm)
/* 24px：设置 / 小电视 二级页的标题、按钮、状态提示（同 ZiTiQuanWeiJunHeiW22 字体） */
LV_FONT_DECLARE(lv_font_zi24_ota)
/* 20px：只含“是否要进入/退出小电视 / 是 / 否”，给小电视的进出确认弹窗用 */
LV_FONT_DECLARE(lv_font_zi20_tv)
/* 24px：只含“跌倒报警 / 检测到 / 请确认 / 我没事 / 关闭”，给跌倒报警弹窗用
 * （原 24px 字库没有“跌倒”这类字形，缺字会显示成方块） */
LV_FONT_DECLARE(lv_font_zi24_fall)

/* weather_icons.c：10 张 100x100 天气图标（黑底），下标见 Weather_CodeIcon() */
extern const lv_image_dsc_t weather_img_dsc[];

/* GUI Guider 生成的 lv_ui 实例通常在工程的 main.c 里定义，这里补上 */
lv_ui guider_ui;

/* ---------- 让滑动手势能冒泡到屏幕 ---------- */
/* GUI Guider 把 GESTURE 事件绑在屏幕对象上，但手势实际落在子控件上；
 * 给整棵控件树加 GESTURE_BUBBLE，手势才会一路冒泡到屏幕的事件回调。 */
static lv_obj_t *s_patched_scr;
static lv_obj_t *s_pz_patched;   /* 配置页补丁状态（forget_screen 里要清） */
static lv_obj_t *s_safe_scr;     /* 已经做过安全区平移的屏幕 */
static int       s_wifi_slot = 1; /* 配置页/开关页共用的 WiFi 槽位号（1~5） */
static lv_timer_t *s_pz_scan_t;  /* 配置页扫描/连接模拟定时器 */
static lv_timer_t *s_pz_conn_t;
/* 自动息屏时长的默认值与允许范围（网页可通过 blank_sec 属性改）。
 * 注意必须定义在下面 s_auto_blank_ms 的初值之前，否则编译报 undeclared。 */
#define AUTO_BLANK_MS_DEFAULT 15000u     /* 默认 15 秒 */
#define AUTO_BLANK_MIN_SEC    5          /* 允许的最小/最大息屏时长（秒） */
#define AUTO_BLANK_MAX_SEC    120

static bool s_screen_off = false;   /* 物理按键2 息屏标志：只关背光/触摸，系统照常运行 */
static bool s_off_by_auto = false;  /* true=自动息屏（触摸可唤醒）；false=按键息屏（触摸被屏蔽） */
static bool s_auto_blank = true;    /* 亮度页“自动息屏”开关：15 秒无操作关背光 */
static uint32_t s_auto_blank_ms = AUTO_BLANK_MS_DEFAULT;  /* 息屏时长，网页可改并持久化 */
static bool s_touch_wake = true;    /* 触摸亮屏：关掉后息屏状态点屏幕不亮，只能按键2 唤醒 */
/* 放腕息屏：抬腕点亮后记录"观看姿态"，重力方向转走并稳定一小会儿就熄屏 */
static bool     s_lower_armed = false;
static float    s_lower_vx = 0, s_lower_vy = 0, s_lower_vz = 0;
static uint32_t s_lower_still_ms = 0;
static uint32_t s_lower_blank_ms = 0;   /* 上次放腕熄屏的时刻：之后短暂抑制抬腕，防止同一次动作把屏幕又点亮 */
static uint8_t s_blk_on_pct = 70;   /* 息屏前亮度，亮屏时恢复 */
/* 手掌盖屏：刚触发的那一下手指还压在屏上，这段时间内不让触摸把自己唤醒。
 * 取值只要盖得住"手掌还贴着"的几十毫秒即可，太长会影响随后正常点按。 */
#define PALM_WAKE_GUARD_MS 600u
/* 反过来：刚被触摸点亮的那一下，手指还压着，别让同一按 200ms 后又被判成"按住息屏"，
 * 否则表现就是"点一下亮、马上又灭"。等手指抬起来再按才算盖屏。 */
#define PALM_BLANK_GUARD_MS 800u
static uint32_t s_palm_ms = 0;      /* 上次手掌盖屏的时刻（lv_tick） */
static uint32_t s_wake_ms = 0;      /* 上次"被点亮"的时刻（lv_tick）：用于抑制同一按的盖屏 */
static uint32_t s_last_act_ms = 0;  /* 最后一次操作（触摸/按键）的 tick */
static lv_obj_t *s_autoblank_sw = NULL; /* 亮度页上的自动息屏开关 */
static uint32_t s_kb_show_ms = 0;       /* 键盘最近一次弹出的时刻（挡住同一次点击的“点外面收键盘”） */

/* ---------- 久坐提醒（zuozhe 页）运行时状态 ---------- */
#define SED_NVS_NS  "sed"
static lv_obj_t   *s_sed_patched;
static lv_obj_t   *s_sed_status_lbl;
static lv_obj_t   *s_sed_btn;                    /* 开始/暂停图标按键（和睡眠页一样） */
static lv_obj_t   *s_sed_btn_lbl;
static lv_obj_t   *s_sed_ta;                     /* 自定义间隔输入框（分钟） */
static int         s_sed_interval_min = 45;      /* 提醒间隔（分钟） */
static int         s_sed_remain_sec = 45 * 60;   /* 距离下次提醒的秒数 */
static bool        s_sed_running = true;         /* true=倒计时中，false=暂停（暂停不清零） */
static uint32_t    s_sed_alarm_tick;             /* 响铃时刻（显示 1 分钟提醒文字） */
static uint32_t    s_sed_last_steps;             /* 上次检查的步数，用于“起身走动即重置” */
static lv_obj_t   *s_sed_popup;                  /* “该起身活动了”大号弹窗 */
static bool        s_sed_alarming;               /* 弹窗没关之前一直间歇响铃 */
static bool        s_sed_beep_on;                /* 当前处于“响”的相位 */
static uint32_t    s_sed_beep_last_ms;           /* 上一次响/停切换时刻 */

#define AUTO_BLANK_NVS_NS   "disp"       /* 开关/时长持久化 */
#define AUTO_BLANK_NVS_KEY  "autoblank"
#define AUTO_BLANK_SEC_KEY  "blanksec"
#define AUTO_BLANK_TOUCH_KEY "touchwake"  /* 触摸亮屏开关 */

/* ---------- 设置/OTA 页运行时状态 ---------- */
static lv_obj_t *s_ota_patched;
static lv_obj_t *s_ota_ver_lbl;        /* “当前版本 vX.Y.Z” */
static lv_obj_t *s_ota_status_lbl;     /* 检查结果提示 */
static lv_obj_t *s_set_panel;          /* “设置”第二页：检查更新 / 版本信息 */
static lv_obj_t *s_music_panel;        /* “音乐”第二页：起风了 / 晴天 */
static lv_obj_t *s_music_song_btn[MUSIC_SONG_COUNT];
static lv_obj_t *s_music_song_lbl[MUSIC_SONG_COUNT];
static lv_obj_t *s_music_status_lbl;
static lv_obj_t *s_music_play_lbl;     /* 底部“开始播放 / 暂停播放” */
static lv_timer_t *s_music_timer;
static lv_obj_t *s_wx_panel;           /* “天气”第二页：7 天预报 */
static lv_obj_t *s_wx_content;         /* 可横向滚动的图表容器（700 宽） */
static lv_obj_t *s_wx_hint;            /* 底部状态文字 */
static lv_timer_t *s_wx_timer;
static uint32_t s_wx_ver_seen;         /* 上次画图用的 Weather_Version() */
/* 天气页状态文字缓存：尺寸必须和 wx_update_hint() 里的 buf 一样大，
 * 否则 snprintf 会被 GCC 判成“可能截断”（-Werror=format-truncation 直接报错） */
static char     s_wx_hint_last[128];
static lv_obj_t *s_ota_popup;          /* 检查/升级结果弹窗 */
static lv_obj_t *s_ota_popup_body;
static int       s_ota_last_check_state;
static int       s_ota_last_upgrade_state;
static int       s_ota_last_progress;

/* 只给子控件加标记；屏幕本身不能加，否则冒泡会一路走到 NULL 而丢弃手势。
 * 同时打开 EVENT_BUBBLE，让按下/松开事件也能冒泡到屏幕上的滑动判定回调。 */
static void mark_children_gesture_bubble(lv_obj_t *o)
{
    uint32_t n = lv_obj_get_child_count(o);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *ch = lv_obj_get_child(o, i);
        lv_obj_add_flag(ch, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_add_flag(ch, LV_OBJ_FLAG_EVENT_BUBBLE);
        mark_children_gesture_bubble(ch);
    }
}

/* ---------- 圆屏安全区 ---------- */
/* 面板是圆角屏，240x280 的四角会被外壳遮住，贴边的文字/按钮会被切掉。
 * 注意：不要用 LVGL 的 transform_scale 整屏缩放——那会给整个屏幕建一个
 * 全屏 transform 图层，每帧都要分配 240x280 的绘制缓冲再重绘，在这块 SPI 屏上
 * 会直接卡到看门狗超时（实测 lv_draw_layer_alloc_buf 里死循环）。
 * 这里改成把越界的控件平移回安全区：开销只在建屏那一次，文字也不会变糊。 */
#define UI_SAFE_X 12
#define UI_SAFE_Y 14

static void clamp_screen_to_safe_area(lv_obj_t *scr)
{
    /* 刚创建/刚设置坐标的控件，coords 还是脏的，先跑一次布局再读坐标 */
    lv_obj_update_layout(scr);

    uint32_t n = lv_obj_get_child_count(scr);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *ch = lv_obj_get_child(scr, i);
        if (lv_obj_get_width(ch) <= 0 || lv_obj_get_height(ch) <= 0)
            continue;

        int32_t w = lv_obj_get_width(ch);
        int32_t h = lv_obj_get_height(ch);

        /* 整屏覆盖层（设置 / 小电视 / 音乐面板、全屏壁纸）不要往安全区里挪，
         * 否则会被推到 (12,14)，四周露出一圈底图。 */
        if (w >= 240 && h >= 280)
            continue;

        int32_t x = lv_obj_get_x(ch);
        int32_t y = lv_obj_get_y(ch);

        if (x < UI_SAFE_X)
            x = UI_SAFE_X;
        if (x + w > 240 - UI_SAFE_X)
            x = 240 - UI_SAFE_X - w;
        if (x < UI_SAFE_X)
            x = UI_SAFE_X;

        if (y < UI_SAFE_Y)
            y = UI_SAFE_Y;
        if (y + h > 280 - UI_SAFE_Y)
            y = 280 - UI_SAFE_Y - h;
        if (y < UI_SAFE_Y)
            y = UI_SAFE_Y;

        if (x != lv_obj_get_x(ch) || y != lv_obj_get_y(ch))
            lv_obj_set_pos(ch, x, y);
    }
}

/* 真机：心率/血氧页不再自动开测，改由页面上的“开始检测/停止检测”按钮控制；
 * 离开测量页时停采样并关掉 MAX30102。注意切屏动画的 act_scr 是延后更新的，
 * 所以这里用“目标屏幕”参数判断，不能用 lv_screen_active()。 */
static void meas_track_screen(bool screen_changed, lv_obj_t *new_scr)
{
    /* 心率页、血氧页各是独立测量页：从任一测量页滑到任何别的屏
     *（包括心率↔血氧互切），都等同于按"停止"——停采样、关灯、保留最后读数。 */
    bool new_is_meas = (new_scr == guider_ui.xinlv || new_scr == guider_ui.xueyang);
    bool was_meas = (UI_GetPage() == PAGE_HR_SPO2);

    if (was_meas && screen_changed) {
        g_health.measuring = false;         /* 停采样 */
        g_health.auto_measuring = false;
        g_health.auto_result = false;
        UI_SetMeasState(MEAS_DONE);         /* 界面回到可开始状态，保留最后读数 */
        Health_SaveLastVital();             /* 落 Flash：重启后还能显示"X 分钟前" */
        MAX30102_Shutdown();                /* 关掉心率传感器 LED，省电 */

        if (!new_is_meas) {
            UI_SetPage(PAGE_MAIN);          /* 彻底离开测量页：页面枚举复位 */
        }
        /* 切到另一个测量页（心率↔血氧）：页面枚举仍是 PAGE_HR_SPO2，
         * 不调 UI_SetPage，否则它会 Health_Reset + 自动开测，等于没停。 */
    }
}

static void patch_home(void);      /* 定义在文件下方，切屏时立即调用 */
static void patch_shezhi(void);
static void patch_wifiledk(void);
static void patch_other(void);
static void patch_bushu(void);
static void patch_sleep(void);
static void patch_zuozhe(void);   /* 久坐提醒页：计时/间隔/开始暂停都在这补 */
static void patch_otaandother(void);  /* 设置页：检查版本 / OTA 升级 */
static void ota_ui_poll(void);        /* 200ms 轮询 OTA 状态 */
static void patch_peizhi(void);
static void home_refresh(void);    /* 首页时间/日期/温湿度一次性刷新 */
static void patch_screen_now(lv_obj_t *scr);
static void forget_screen(lv_obj_t *scr);   /* 清掉某个屏幕的 guider_ui 指针 */
static void sed_save(void);                 /* 久坐提醒状态落盘（定义在下方） */

static void nav_to(lv_obj_t **scr, bool *scr_del, bool *old_del,
                   ui_setup_scr_t setup, lv_screen_load_anim_t anim)
{
    lv_obj_t *old_scr = lv_screen_active();

    /* 真机 SPI 屏每帧整屏重刷较慢：缩短动画时长并去掉延迟，滑动更跟手（原 200/200） */
    ui_load_scr_animation(&guider_ui, scr, *scr_del, old_del, setup, anim, 100, 0, false, true);

    /* 立刻清掉刚离开屏幕的 guider_ui 指针：旧屏对象要等动画结束才真正释放，
     * 如果指针留到 200ms 的 patch_timer 才清，新屏很可能复用旧屏地址，
     * 下一次滑动会把“当前屏”认成旧屏、走进错误分支（例如心率页左滑却回主页）。 */
    if (old_scr != NULL && old_scr != *scr)
        forget_screen(old_scr);

    /* “已打补丁 / 已做安全区”的记录也可能指向被内存复用过的旧屏，统一作废 */
    if (s_patched_scr != *scr)
        s_patched_scr = NULL;
    if (s_safe_scr != *scr)
        s_safe_scr = NULL;

    /* 先判断"屏幕是否真的换了"：心率↔血氧互切也算换了，要停止上一次测量。
     * 注意这里必须在 forget_screen 之后调也没关系——new_scr 指针仍有效。 */
    meas_track_screen(old_scr != NULL && old_scr != *scr, *scr);

    /* 新屏一建好就立刻打补丁 + 安全区平移 + 状态刷新，
     * 避免先看到设计稿里的默认值（步数 1000、睡眠按钮重叠、首页旧时间）再“跳”一下。
     * 首页的壁纸/字色重套也在这个函数尾部（同一帧、渲染之前），不在这里重复调。 */
    patch_screen_now(*scr);
}

static void other_save_values(void);   /* other 屏手动输入值写回 g_health */
lv_obj_t *sim_kb_get(void);            /* 适配层自带键盘（定义在文件下方） */

/* 预警设置弹窗的“键盘输入阈值”状态：切屏收键盘时要顺手把编辑态收干净，
 * 所以这里先声明，具体实现在弹窗那一段。 */
static bool s_pop_editing;
static void pop_edit_stop(bool apply);

/* 立即收起键盘并解除绑定（切屏/离开输入页时用，避免键盘残留到别的页面） */
static void hide_kb_now(void)
{
    if (s_pop_editing)
        pop_edit_stop(false);          /* 阈值输入中被打断：不写回，恢复按钮 */

    lv_obj_t *kb = sim_kb_get();
    if (kb == NULL)
        return;

    lv_obj_t *ta = lv_keyboard_get_textarea(kb);
    lv_keyboard_set_textarea(kb, NULL);
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    if (ta != NULL && lv_obj_is_valid(ta))
        lv_obj_remove_state(ta, LV_STATE_FOCUSED);
}

static void swipe_nav(int dir)   /* dir>0: 右滑，dir<0: 左滑 */
{
    lv_obj_t *cur = lv_screen_active();
    hide_kb_now();   /* 切页前先收键盘，避免键盘跟着滑到下一页 */

    if (cur == guider_ui.Home) {
        if (dir > 0)
            nav_to(&guider_ui.shezhi, &guider_ui.shezhi_del, &guider_ui.Home_del, setup_scr_shezhi, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
        else
            nav_to(&guider_ui.xinlv, &guider_ui.xinlv_del, &guider_ui.Home_del, setup_scr_xinlv, LV_SCR_LOAD_ANIM_MOVE_LEFT);
    } else if (cur == guider_ui.shezhi) {
        if (dir < 0)
            nav_to(&guider_ui.Home, &guider_ui.Home_del, &guider_ui.shezhi_del, setup_scr_Home, LV_SCR_LOAD_ANIM_MOVE_LEFT);
        else
            nav_to(&guider_ui.other, &guider_ui.other_del, &guider_ui.shezhi_del, setup_scr_other, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
    } else if (cur == guider_ui.other) {
        if (dir < 0) {
            other_save_values();   /* 离开手动输入页即保存血压/血糖 */
            nav_to(&guider_ui.shezhi, &guider_ui.shezhi_del, &guider_ui.other_del, setup_scr_shezhi, LV_SCR_LOAD_ANIM_MOVE_LEFT);
        }
    } else if (cur == guider_ui.xinlv) {
        if (dir > 0)
            nav_to(&guider_ui.Home, &guider_ui.Home_del, &guider_ui.xinlv_del, setup_scr_Home, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
        else
            nav_to(&guider_ui.xueyang, &guider_ui.xueyang_del, &guider_ui.xinlv_del, setup_scr_xueyang, LV_SCR_LOAD_ANIM_MOVE_LEFT);
    } else if (cur == guider_ui.xueyang) {
        if (dir > 0)
            nav_to(&guider_ui.xinlv, &guider_ui.xinlv_del, &guider_ui.xueyang_del, setup_scr_xinlv, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
        else
            nav_to(&guider_ui.bushu, &guider_ui.bushu_del, &guider_ui.xueyang_del, setup_scr_bushu, LV_SCR_LOAD_ANIM_MOVE_LEFT);
    } else if (cur == guider_ui.bushu) {
        if (dir > 0)
            nav_to(&guider_ui.xueyang, &guider_ui.xueyang_del, &guider_ui.bushu_del, setup_scr_xueyang, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
        else
            nav_to(&guider_ui.sleep, &guider_ui.sleep_del, &guider_ui.bushu_del, setup_scr_sleep, LV_SCR_LOAD_ANIM_MOVE_LEFT);
    } else if (cur == guider_ui.sleep) {
        if (dir > 0)
            nav_to(&guider_ui.bushu, &guider_ui.bushu_del, &guider_ui.sleep_del, setup_scr_bushu, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
        else
            nav_to(&guider_ui.zuozhe, &guider_ui.zuozhe_del, &guider_ui.sleep_del, setup_scr_zuozhe, LV_SCR_LOAD_ANIM_MOVE_LEFT);
    } else if (cur == guider_ui.zuozhe) {
        if (dir < 0)   /* 左滑 → 设置页（用户要求的顺序） */
            nav_to(&guider_ui.OTAandother, &guider_ui.OTAandother_del, &guider_ui.zuozhe_del, setup_scr_OTAandother, LV_SCR_LOAD_ANIM_MOVE_LEFT);
        else           /* 右滑 → 睡眠页 */
            nav_to(&guider_ui.sleep, &guider_ui.sleep_del, &guider_ui.zuozhe_del, setup_scr_sleep, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
    } else if (cur == guider_ui.OTAandother) {
        if (dir > 0)
            nav_to(&guider_ui.zuozhe, &guider_ui.zuozhe_del, &guider_ui.OTAandother_del, setup_scr_zuozhe, LV_SCR_LOAD_ANIM_MOVE_RIGHT);
    }
}

/* 竖向切屏：主页上方是配置页、下方是 WiFi/亮度页。
 * 下滑 = 把上面的页面拽下来 → 进配置页；上滑 = 把下面的页面推上来 → 进亮度页。
 * 动画跟随物理方向（新屏从上方落下 OVER_TOP / 从下方升起 OVER_BOTTOM）。
 * 注意：配置页(WiFi)只出不往回 —— 退出统一走左上角「<」返回键，
 *       下滑不再回主页（那页的 WiFi 列表本身也要下滑滚动，容易误退）。 */
static void swipe_nav_vertical(int dir)   /* dir>0: 下滑，dir<0: 上滑 */
{
    lv_obj_t *cur = lv_screen_active();
    hide_kb_now();   /* 竖向切页同样先收键盘 */

    if (cur == guider_ui.Home) {
        if (dir > 0)
            nav_to(&guider_ui.peizhi, &guider_ui.peizhi_del, &guider_ui.Home_del, setup_scr_peizhi, LV_SCR_LOAD_ANIM_OVER_TOP);
        else
            nav_to(&guider_ui.wifiledk, &guider_ui.wifiledk_del, &guider_ui.Home_del, setup_scr_wifiledk, LV_SCR_LOAD_ANIM_OVER_BOTTOM);
    } else if (cur == guider_ui.wifiledk && dir > 0) {
        nav_to(&guider_ui.Home, &guider_ui.Home_del, &guider_ui.wifiledk_del, setup_scr_Home, LV_SCR_LOAD_ANIM_OVER_TOP);
    }
    /* guider_ui.peizhi：下滑不再回主页，只认返回键 */
}

/* 真机触摸滑动由 CST816 的手势寄存器(GestureID)上报方向；
 * 点击仍走 LVGL 指针输入。这里把四种滑动方向映射到适配层的切屏。 */
void lv_ui_handle_gesture(uint8_t gesture)
{
    if (s_screen_off)
        return;   /* 息屏期间不响应滑动，避免黑屏时误切页 */

    /* 小电视播放中：任何手势都忽略（含上滑），只有长按物理按键1才能弹退出确认 */
    if (TV_Active())
        return;

    /* 音乐面板打开时忽略所有滑动手势：右滑不能退回上一页，
     * 也不能把正在放的歌切走；退出音乐页只走左上角返回键。 */
    if (s_music_panel != NULL && lv_obj_is_valid(s_music_panel) &&
        !lv_obj_has_flag(s_music_panel, LV_OBJ_FLAG_HIDDEN))
        return;

    /* 天气页开着：左右滑是用来翻后面几天的，别当成切屏。
     * 退出天气页走左上角返回键（和设置/音乐两个面板一致）。 */
    if (s_wx_panel != NULL && lv_obj_is_valid(s_wx_panel) &&
        !lv_obj_has_flag(s_wx_panel, LV_OBJ_FLAG_HIDDEN))
        return;

    /* 离开音乐页/切到其它页就把蜂鸣器音乐停掉，别让声音跟着跑 */
    Music_Stop();

    switch (gesture) {
    case LEFTGLIDE:   /* 左滑 */
        swipe_nav(-1);
        break;
    case RIGHTGLIDE:  /* 右滑 */
        swipe_nav(1);
        break;
    case UPGLIDE:     /* 上滑 */
        swipe_nav_vertical(-1);
        break;
    case DOWNGLIDE:   /* 下滑 */
        swipe_nav_vertical(1);
        break;
    default:
        break;
    }
}

/* ---------- 自动息屏（15 秒无操作） ---------- */
/* 开关状态存 NVS，重启后保持 */
static void autoblank_load(void)
{
    nvs_handle_t h;
    uint8_t v = 1;
    if (nvs_open(AUTO_BLANK_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, AUTO_BLANK_NVS_KEY, &v) == ESP_OK)
            s_auto_blank = (v != 0);
        uint32_t sec = 0;
        if (nvs_get_u32(h, AUTO_BLANK_SEC_KEY, &sec) == ESP_OK &&
            sec >= AUTO_BLANK_MIN_SEC && sec <= AUTO_BLANK_MAX_SEC) {
            s_auto_blank_ms = sec * 1000u;   /* 上次网页设过的时长 */
        }
        uint8_t tw = 1;
        if (nvs_get_u8(h, AUTO_BLANK_TOUCH_KEY, &tw) == ESP_OK)
            s_touch_wake = (tw != 0);
        nvs_close(h);
    }
}

/* 网页下发新的息屏时长（秒）：限幅、持久化，并重新开始计时（别刚改完就熄屏） */
void lv_ui_set_auto_blank_sec(int sec)
{
    if (sec < AUTO_BLANK_MIN_SEC) sec = AUTO_BLANK_MIN_SEC;
    if (sec > AUTO_BLANK_MAX_SEC) sec = AUTO_BLANK_MAX_SEC;
    if ((uint32_t)sec * 1000u == s_auto_blank_ms)
        return;

    s_auto_blank_ms = (uint32_t)sec * 1000u;
    s_last_act_ms = lv_tick_get();

    nvs_handle_t h;
    if (nvs_open(AUTO_BLANK_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u32(h, AUTO_BLANK_SEC_KEY, (uint32_t)sec);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI("UI", "自动息屏时长改为 %d 秒", sec);
}

int lv_ui_get_auto_blank_sec(void)
{
    return (int)(s_auto_blank_ms / 1000u);
}

/** 触摸亮屏：false = 息屏后点屏幕不亮（同时屏蔽触摸，防误点），只能按键2 唤醒 */
void lv_ui_set_touch_wake(bool on)
{
    if (s_touch_wake == on)
        return;
    s_touch_wake = on;

    nvs_handle_t h;
    if (nvs_open(AUTO_BLANK_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, AUTO_BLANK_TOUCH_KEY, on ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }

    /* 当前正黑着屏就立刻生效，不用等下一次熄屏 */
    lv_indev_t *indev = lv_indev_get_next(NULL);
    if (indev != NULL && s_screen_off)
        lv_indev_enable(indev, on);

    ESP_LOGI("UI", "触摸亮屏：%s", on ? "开" : "关");
}

bool lv_ui_get_touch_wake(void)
{
    return s_touch_wake;
}

static void autoblank_save(void)
{
    nvs_handle_t h;
    if (nvs_open(AUTO_BLANK_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, AUTO_BLANK_NVS_KEY, s_auto_blank ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
}

/* 自动息屏时保留触摸：一碰就恢复背光（按键息屏则屏蔽触摸，由按键2唤醒） */
/* 无条件点亮：抬腕 / 按键走这条，不受"触摸亮屏"开关影响。
 * 顺带把触摸恢复——黑屏期间可能因为触摸亮屏关着而屏蔽过。 */
static void screen_wake_force(void)
{
    if (!s_screen_off)
        return;
    s_screen_off = false;
    s_off_by_auto = false;
    s_lower_armed = false;          /* 非抬腕唤醒不再"放腕即熄" */
    s_wake_ms = lv_tick_get();      /* 记下点亮时刻：这次按压不再判"按住息屏" */

    lv_indev_t *indev = lv_indev_get_next(NULL);
    if (indev != NULL)
        lv_indev_enable(indev, true);

    LCD_SetBrightness(s_blk_on_pct ? s_blk_on_pct : 70);
}

/* 触摸唤醒：只要"触摸亮屏"开着，任何息屏方式（自动/按键/手掌）都能碰醒。
 * 原来还要求 s_off_by_auto（自动息屏），导致按键息屏后怎么点都不亮。 */
static void screen_wake_if_auto(void)
{
    if (!s_touch_wake)
        return;
    if (s_screen_off)
        screen_wake_force();
}

/* 任何用户操作（触摸/按键）都重置 15 秒计时 */
static void lv_ui_note_activity(void)
{
    s_last_act_ms = lv_tick_get();
    screen_wake_if_auto();
}

/* 触摸按下：算一次操作，同时能从自动息屏状态唤醒 */
static void watch_indev_event_cb(lv_event_t *e)
{
    (void)e;
    /* 手掌盖屏刚触发时手指还压在屏上，别让这一下把自己又唤醒 */
    if (lv_tick_elaps(s_palm_ms) < PALM_WAKE_GUARD_MS)
        return;
    lv_ui_note_activity();
}

static void autoblank_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED)
        return;
    s_auto_blank = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    autoblank_save();
    lv_ui_note_activity();   /* 刚点过开关，重新计时 */
}

/* 每秒检查一次：到 15 秒且没在测量 → 关背光 */
static void autoblank_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_auto_blank || s_screen_off)
        return;
    /* 测量/自动检测过程中不熄屏，避免看不到结果 */
    if (g_health.measuring || g_health.auto_measuring) {
        s_last_act_ms = lv_tick_get();
        return;
    }
    /* 久坐弹窗没关 / OTA 正在下载升级：保持亮屏 */
    if (s_sed_alarming || OTA_UpgradeState() == OTA_UPGRADE_RUNNING) {
        s_last_act_ms = lv_tick_get();
        return;
    }
    /* 小电视播放中：一直亮屏，不然 15 秒后背光就灭了，视频等于看不到 */
    if (TV_Active()) {
        s_last_act_ms = lv_tick_get();
        return;
    }
    if (lv_tick_elaps(s_last_act_ms) < s_auto_blank_ms)
        return;

    s_blk_on_pct = LCD_GetBrightness();
    if (s_blk_on_pct < 10)
        s_blk_on_pct = 10;
    s_screen_off = true;
    s_off_by_auto = true;    /* 触摸保留，可唤醒 */
    LCD_SetBrightness(0);

    /* "触摸亮屏"关掉时，黑屏期间直接屏蔽触摸，免得点到看不见的控件 */
    if (!s_touch_wake) {
        lv_indev_t *indev = lv_indev_get_next(NULL);
        if (indev != NULL)
            lv_indev_enable(indev, false);
    }
}

/* ---------- 抬腕亮屏（只在“自动息屏”状态下生效） ---------- */
/* 思路：重力方向在 1 秒多内转过 >40°，随后稳定 0.5 秒 → 判定抬腕。
 * 走路时手臂来回摆是持续变化的，不稳定，不会误触发。 */
#define RISE_TURN_COS    0.77f   /* 与基线夹角约 >40° 视为“转起来” */
#define RISE_STILL_COS   0.99f   /* 相邻采样几乎不动（<约 8°） */
#define RISE_STILL_MS    500u    /* 稳定这么久才点亮 */
#define RISE_BASE_MS     1200u   /* 基线跟随周期 */
/* 放腕息屏：抬腕点亮后，重力方向从"观看姿态"转走约 >55° 并稳定一小会儿就熄屏 */
#define LOWER_TURN_COS   0.57f   /* cos55°≈0.57，转走超过这个角度算"放腕" */
#define LOWER_STILL_MS   300u    /* 稳定这么久才熄屏，滤掉手抖 */

void lv_ui_raise_wake_check(int ax, int ay, int az)
{
    static bool inited = false;
    static float gx, gy, gz;          /* 低通后的重力方向 */
    static float bx, by, bz;          /* 基线（1.2s 前） */
    static float px, py, pz;          /* 上一帧 */
    static uint32_t base_ms = 0, still_ms = 0;
    static bool saw_rise = false;

    uint32_t now = lv_tick_get();
    float fx = (float)ax, fy = (float)ay, fz = (float)az;

    if (!inited) {
        gx = bx = px = fx;
        gy = by = py = fy;
        gz = bz = pz = fz;
        base_ms = now;
        inited = true;
        return;
    }

    /* 低通，滤掉手抖和走路的高频抖动 */
    gx += (fx - gx) * 0.25f;
    gy += (fy - gy) * 0.25f;
    gz += (fz - gz) * 0.25f;

    float n  = sqrtf(gx * gx + gy * gy + gz * gz);
    float nb = sqrtf(bx * bx + by * by + bz * bz);
    float np = sqrtf(px * px + py * py + pz * pz);
    if (n < 200.0f || nb < 200.0f || np < 200.0f) {   /* 数据无效：重置 */
        bx = px = gx; by = py = gy; bz = pz = gz;
        base_ms = now; still_ms = 0; saw_rise = false;
        return;
    }

    float cos_base = (gx * bx + gy * by + gz * bz) / (n * nb);
    float cos_prev = (gx * px + gy * py + gz * pz) / (n * np);

    if (cos_base < RISE_TURN_COS) {      /* 相对基线转了较大角度 */
        saw_rise = true;
        if (still_ms == 0)
            still_ms = now;
    }

    if (saw_rise) {
        if (cos_prev > RISE_STILL_COS) { /* 这一帧几乎没动 */
            if (still_ms == 0)
                still_ms = now;
            if (now - still_ms >= RISE_STILL_MS) {
                /* 刚放腕熄屏的 800ms 内不认抬腕：同一次放腕动作会被这里再识别一次，
                 * 表现为"熄屏、闪一下、又亮"。 */
                if (s_screen_off && s_off_by_auto && (now - s_lower_blank_ms > 800u)) {
                    s_last_act_ms = lv_tick_get();  /* 抬腕：点亮并重新计时 */
                    screen_wake_force();            /* 抬腕不受"触摸亮屏"开关影响 */
                    /* 记录观看姿态，开始"放腕息屏"检测 */
                    s_lower_armed = true;
                    s_lower_vx = gx; s_lower_vy = gy; s_lower_vz = gz;
                    s_lower_still_ms = 0;
                }
                saw_rise = false;
                still_ms = 0;
                bx = gx; by = gy; bz = gz;
                base_ms = now;
            }
        } else {
            still_ms = now;             /* 还在动：稳定起点顺延 */
        }
    }

    /* ---- 放腕息屏：抬腕点亮后，重力方向从"观看姿态"转走 >55° 并稳定就熄屏 ---- */
    if (s_lower_armed && !s_screen_off) {
        float nv = sqrtf(s_lower_vx * s_lower_vx + s_lower_vy * s_lower_vy + s_lower_vz * s_lower_vz);
        if (nv >= 200.0f) {
            float cos_lower = (gx * s_lower_vx + gy * s_lower_vy + gz * s_lower_vz) / (n * nv);
            if (cos_lower < LOWER_TURN_COS) {            /* 转走了 = 放腕 */
                if (s_lower_still_ms == 0)
                    s_lower_still_ms = now;
                if (now - s_lower_still_ms >= LOWER_STILL_MS) {
                    /* 放腕：息屏（和自动息屏一样，触摸/抬腕还能再唤醒） */
                    s_blk_on_pct = LCD_GetBrightness();
                    if (s_blk_on_pct < 10)
                        s_blk_on_pct = 10;
                    s_screen_off  = true;
                    s_off_by_auto = true;
                    LCD_SetBrightness(0);
                    if (!s_touch_wake) {
                        lv_indev_t *indev = lv_indev_get_next(NULL);
                        if (indev != NULL)
                            lv_indev_enable(indev, false);
                    }
                    s_lower_armed = false;
                    s_lower_still_ms = 0;
                    s_lower_blank_ms = now;

                    /* 关键：抬腕检测的基线也重置到"放腕后"的姿态，并清掉正在判定的抬腕。
                     * 否则放腕这个转动会被当成抬腕，稳定 500ms 后把屏幕又点亮。 */
                    bx = gx; by = gy; bz = gz;
                    base_ms = now;
                    saw_rise = false;
                    still_ms = 0;

                    ESP_LOGI("UI", "放腕息屏");
                }
            } else {
                s_lower_still_ms = now;                 /* 还对着看，顺延 */
            }
        }
    }

    if (now - base_ms >= RISE_BASE_MS) { /* 基线慢跟随 */
        bx = gx; by = gy; bz = gz;
        base_ms = now;
        if (!saw_rise)
            still_ms = 0;
    }

    px = gx; py = gy; pz = gz;
}

/* ---------- 物理按键：按键1 回主页 / 按键2 息屏亮屏 ---------- */

/* 取某屏幕的 _del 标志（ui_load_scr_animation 离开屏幕时会把它置 true） */
static bool *scr_del_ptr(lv_obj_t *scr)
{
    static bool s_fallback_del = true;   /* 兜底，避免传 NULL 进去被解引用 */
    if (scr == guider_ui.other)    return &guider_ui.other_del;
    if (scr == guider_ui.shezhi)   return &guider_ui.shezhi_del;
    if (scr == guider_ui.Home)     return &guider_ui.Home_del;
    if (scr == guider_ui.wifiledk) return &guider_ui.wifiledk_del;
    if (scr == guider_ui.xinlv)    return &guider_ui.xinlv_del;
    if (scr == guider_ui.xueyang)  return &guider_ui.xueyang_del;
    if (scr == guider_ui.bushu)    return &guider_ui.bushu_del;
    if (scr == guider_ui.sleep)    return &guider_ui.sleep_del;
    if (scr == guider_ui.zuozhe)   return &guider_ui.zuozhe_del;
    if (scr == guider_ui.OTAandother) return &guider_ui.OTAandother_del;
    if (scr == guider_ui.peizhi)   return &guider_ui.peizhi_del;
    return &s_fallback_del;
}

/* 按键1：任意界面直接回主页（已经在主页则什么都不做） */
void lv_ui_goto_home(void)
{
    lv_ui_note_activity();           /* 按键也算一次操作，自动息屏重新计时 */

    /* 小电视播放中：单击按键1 不切页（视频必须留在最上层），退出只能长按按键1 */
    if (TV_Active())
        return;

    Music_Stop();

    lv_obj_t *cur = lv_screen_active();
    if (cur == NULL || cur == guider_ui.Home)
        return;

    hide_kb_now();                               /* 先收键盘，避免跟着切到首页 */
    if (cur == guider_ui.other)
        other_save_values();                     /* 手动输入的血压/血糖先存回 g_health */

    nav_to(&guider_ui.Home, &guider_ui.Home_del, scr_del_ptr(cur),
           setup_scr_Home, LV_SCR_LOAD_ANIM_NONE);
}

/* 按键2：息屏/亮屏。只关背光与触摸输入，LVGL 定时器、传感器采集、计步都不停 */
bool lv_ui_toggle_display(void)
{
    lv_indev_t *indev = lv_indev_get_next(NULL);

    if (!s_screen_off) {
        s_blk_on_pct = LCD_GetBrightness();
        if (s_blk_on_pct < 10)
            s_blk_on_pct = 10;          /* 0 亮度等于黑屏，恢复时兜底到可见档 */
        s_screen_off = true;
        s_off_by_auto = false;                         /* 按键息屏 */
        LCD_SetBrightness(0);                          /* 关背光：屏幕熄灭 */
        /* 触摸亮屏开着就保留触摸（碰一下即亮）；关掉才屏蔽，防误触 */
        if (indev != NULL && !s_touch_wake)
            lv_indev_enable(indev, false);
    } else {
        s_screen_off = false;
        s_off_by_auto = false;
        s_lower_armed = false;
        if (indev != NULL)
            lv_indev_enable(indev, true);
        LCD_SetBrightness(s_blk_on_pct);               /* 恢复息屏前亮度 */
    }

    /* 注意：这里不能调 lv_ui_note_activity()——它内部会走 screen_wake_if_auto()，
     * 触摸亮屏开着时会把黑屏先点亮，于是上面判断 s_screen_off 又走"息屏"分支，
     * 按键2 就变成"永远只能息屏"了。只重置计时即可。 */
    s_last_act_ms = lv_tick_get();
    return !s_screen_off;   /* true = 已点亮 */
}

/* 手掌盖屏 → 息屏（就是"按住屏幕不动"）。
 *
 * CST816 只有单点坐标，没有接触面积/压力寄存器，所以"整只手掌盖住"无法用硬件判断，
 * 由 lv_port.c 的触摸回调按"同一位置按住不动 >= 200ms"来近似触发（注释在那边）。
 *
 * 和"触摸亮屏"绑成同一个开关（网页「触摸亮屏/息屏」）：
 *   开 → 点屏幕亮屏 + 按住屏幕息屏，都是触摸行为
 *   关 → 触摸整套休眠：按住不息屏，息屏后点屏幕也不亮，只能按按键2
 *
 * 另有一道防抖：刚被触摸点亮的那一按（PALM_BLANK_GUARD_MS 内）不判盖屏，
 * 否则"点一下亮"会被同一次按压在 200ms 后当成按住，屏幕亮了又灭。
 */
void lv_ui_palm_cover(void)
{
    if (!s_touch_wake)
        return;                        /* 触摸亮屏关掉：按住息屏一起关掉 */

    if (s_screen_off)
        return;                        /* 已经黑着，不重复处理 */

    if (lv_tick_elaps(s_wake_ms) < PALM_BLANK_GUARD_MS)
        return;                        /* 这一按刚把屏幕点亮，别再判成"按住" */

    s_palm_ms = lv_tick_get();         /* 记下时刻，给触摸唤醒留个静默期 */

    s_blk_on_pct = LCD_GetBrightness();
    if (s_blk_on_pct < 10)
        s_blk_on_pct = 10;             /* 兜底到可见档，别恢复成 0 */
    s_screen_off  = true;
    s_off_by_auto = s_auto_blank;      /* 关键：决定抬腕能不能唤醒 */
    LCD_SetBrightness(0);
    /* 触摸一定是开着的（关掉的话开头就返回了），所以不用屏蔽 indev：
     * 黑屏后碰一下就能亮，和"触摸亮屏"开关保持一致。 */
}

/* 退出睡眠模式时由电源模块调用：不管进入前是"亮屏""自动息屏"还是"按键息屏"，
 * 都强制恢复成亮屏状态，否则会停在黑屏、用户以为死机。 */
void lv_ui_force_screen_on(void)
{
    lv_indev_t *indev = lv_indev_get_next(NULL);

    s_screen_off  = false;
    s_off_by_auto = false;
    if (indev != NULL)
        lv_indev_enable(indev, true);

    if (s_blk_on_pct < 10 || s_blk_on_pct > 100)
        s_blk_on_pct = 60;                 /* 兜底到一个可见档位 */
    LCD_SetBrightness(s_blk_on_pct);

    s_last_act_ms = lv_tick_get();         /* 重新开始 15 秒自动息屏计时 */
}

/* ---------- 预警设置：4 个图标点击切换选中态 ---------- */
/* GUI Guider 里选了 CHECKABLE 但图像四个状态用的是同一张图，看不出选中；
 * 这里补一层选中态样式（蓝底 + 图标着色），并保证同一时间只有一个被选中。 */
#define SHEZHI_SEL_COLOR 0x19a5ff

static lv_obj_t *s_shezhi_patched;

static void popup_open(int cat);

/* 选中框统一尺寸，不再贴着各图标大小画，避免五个图标边框大小不一致 */
#define SHEZHI_SEL_W 70
#define SHEZHI_SEL_H 54

static lv_obj_t *s_sel_frame;

static void shezhi_sel_show(lv_obj_t *btn)
{
    if (s_sel_frame == NULL || !lv_obj_is_valid(s_sel_frame) || btn == NULL)
        return;

    lv_area_t a;
    lv_obj_get_coords(btn, &a);
    int cx = (a.x1 + a.x2) / 2;
    int cy = (a.y1 + a.y2) / 2;

    int x = cx - SHEZHI_SEL_W / 2;
    int y = cy - SHEZHI_SEL_H / 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > 240 - SHEZHI_SEL_W) x = 240 - SHEZHI_SEL_W;
    if (y > 280 - SHEZHI_SEL_H) y = 280 - SHEZHI_SEL_H;

    lv_obj_set_pos(s_sel_frame, x, y);
    lv_obj_remove_flag(s_sel_frame, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_sel_frame);
}

static void shezhi_sel_create(lv_obj_t *scr)
{
    if (s_sel_frame != NULL && lv_obj_is_valid(s_sel_frame))
        return;

    s_sel_frame = lv_obj_create(scr);
    lv_obj_set_size(s_sel_frame, SHEZHI_SEL_W, SHEZHI_SEL_H);
    lv_obj_remove_flag(s_sel_frame, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scrollbar_mode(s_sel_frame, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(s_sel_frame, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_sel_frame, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_sel_frame, lv_color_hex(SHEZHI_SEL_COLOR), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(s_sel_frame, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_sel_frame, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_sel_frame, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_sel_frame, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_flag(s_sel_frame, LV_OBJ_FLAG_HIDDEN);
}

/* ---------- 预警设置弹窗：点图标弹出对应分类的阈值 ---------- */
#define POP_HR       0   /* 心率：HR 上下限 */
#define POP_SPO2     1   /* 血氧：SpO2 下限 */
#define POP_TEMP     2   /* 体表温湿度：温度上下限 + 湿度上下限 */
#define POP_SLEEP    3   /* 睡眠：睡眠时长下限 */
#define POP_EXERCISE 4   /* 运动：运动时长下限 */
#define POP_NONE     5   /* 预留：暂无阈值 */

typedef struct {
    const char *name;   /* 项名 */
    const char *unit;   /* 单位 */
    float min;          /* 可调下限 */
    float max;          /* 可调上限 */
    float step;         /* 加减步进 */
    bool  is_int;       /* 是否整数显示 */
} ThrMeta;

static const ThrMeta s_thr_hr[2] = {
    { "心率上限", "次/分", 90.0f, 180.0f, 1.0f, true },
    { "心率下限", "次/分", 40.0f,  80.0f, 1.0f, true },
};
static const ThrMeta s_thr_spo2[1] = {
    { "血氧下限", "%", 88.0f, 96.0f, 1.0f, true },
};
static const ThrMeta s_thr_temp[4] = {
    { "温度上限", "℃", 36.5f, 39.5f, 0.1f, false },
    { "温度下限", "℃", 33.0f, 34.0f, 0.1f, false },
    { "湿度上限", "%",  60.0f, 95.0f, 1.0f,  true },
    { "湿度下限", "%",  10.0f, 50.0f, 1.0f,  true },
};
static const ThrMeta s_thr_sleep[1] = {
    { "睡眠下限", "小时", 4.0f, 10.0f, 0.5f, false },
};
static const ThrMeta s_thr_exercise[1] = {
    { "运动下限", "步", 1000.0f, 20000.0f, 500.0f, true },
};

/* 模拟器侧暂存湿度/睡眠/运动阈值（真机 AlertThresholds 目前只有温度字段） */
static float s_hum_high = 80.0f;
static float s_hum_low  = 20.0f;
static float s_sleep_thr_hours = 6.0f;

/* 睡眠阈值（小时）持久化：原来只是屏上的临时值，重启回 6.0。
 * 存成整数（小时×10）避免 NVS 里塞 float 的字节序麻烦。
 * 注意：这个值目前只用于设置页回显，还没有驱动任何"睡眠不足"逻辑。 */
#define SLEEP_THR_NVS_NS   "alert"
#define SLEEP_THR_NVS_KEY  "slpthr"

static void sleep_thr_load(void)
{
    nvs_handle_t h;
    uint32_t v = 0;
    if (nvs_open(SLEEP_THR_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u32(h, SLEEP_THR_NVS_KEY, &v) == ESP_OK && v >= 10 && v <= 144)
            s_sleep_thr_hours = (float)v / 10.0f;   /* 1.0 ~ 14.4 小时 */
        nvs_close(h);
    }
}

static void sleep_thr_save(void)
{
    nvs_handle_t h;
    if (nvs_open(SLEEP_THR_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u32(h, SLEEP_THR_NVS_KEY, (uint32_t)(s_sleep_thr_hours * 10.0f + 0.5f));
        nvs_commit(h);
        nvs_close(h);
    }
}

/** 供云端上报：睡眠充足阈值（小时）。设置页里改，网页拿它判断睡眠是否不足 */
float lv_ui_get_sleep_thr_hours(void)
{
    return s_sleep_thr_hours;
}

static int   s_exercise_thr_steps = 3000;

static lv_obj_t *s_pop_back;
static lv_obj_t *s_pop_name;
static lv_obj_t *s_pop_val;
static lv_obj_t *s_pop_unit;
static lv_obj_t *s_pop_hint;
static lv_obj_t *s_pop_nav[2];
static lv_obj_t *s_pop_pm[2];
static lv_obj_t *s_pop_save;
static lv_obj_t *s_pop_cancel;      /* 取消：编辑时和保存一起临时藏起来 */
static lv_obj_t *s_pop_kb_btn;      /* 数值右侧的键盘图标：点了弹键盘直接输入 */
static lv_obj_t *s_pop_ta;          /* 键盘输入框（和数值标签同一个位置，二选一显示） */
static lv_obj_t *s_pop_test;        /* 右上角喇叭图标：试听报警音，验证蜂鸣器 */

static const ThrMeta *s_pop_meta;
static int   s_pop_cat;
static int   s_pop_count;
static int   s_pop_idx;
static float s_pop_vals[4];

static void pop_hidden(lv_obj_t *o, bool hidden)
{
    if (o == NULL)
        return;
    if (hidden)
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void pop_refresh(void)
{
    char buf[40];

    if (s_pop_cat == POP_NONE) {
        lv_label_set_text(s_pop_name, "睡眠 / 运动");
        lv_label_set_text(s_pop_val, "");
        lv_label_set_text(s_pop_unit, "");
        lv_label_set_text(s_pop_hint, "暂无预警阈值");
        pop_hidden(s_pop_val, true);
        pop_hidden(s_pop_unit, true);
        pop_hidden(s_pop_nav[0], true);
        pop_hidden(s_pop_nav[1], true);
        pop_hidden(s_pop_pm[0], true);
        pop_hidden(s_pop_pm[1], true);
        pop_hidden(s_pop_save, true);
        pop_hidden(s_pop_cancel, true);
        pop_hidden(s_pop_kb_btn, true);
        pop_hidden(s_pop_ta, true);
        pop_hidden(s_pop_hint, false);
        return;
    }

    const ThrMeta *m = &s_pop_meta[s_pop_idx];
    snprintf(buf, sizeof(buf), "%s (%d/%d)", m->name, s_pop_idx + 1, s_pop_count);
    lv_label_set_text(s_pop_name, buf);

    if (m->is_int)
        snprintf(buf, sizeof(buf), "%d", (int)s_pop_vals[s_pop_idx]);
    else
        snprintf(buf, sizeof(buf), "%.1f", (double)s_pop_vals[s_pop_idx]);
    lv_label_set_text(s_pop_val, buf);
    lv_label_set_text(s_pop_unit, m->unit);

    /* 输入结束后恢复成“数值 + 按钮”的常态显示 */
    pop_hidden(s_pop_ta, true);
    pop_hidden(s_pop_val, false);
    pop_hidden(s_pop_unit, false);
    pop_hidden(s_pop_nav[0], s_pop_count <= 1);
    pop_hidden(s_pop_nav[1], s_pop_count <= 1);
    pop_hidden(s_pop_pm[0], false);
    pop_hidden(s_pop_pm[1], false);
    pop_hidden(s_pop_save, false);
    pop_hidden(s_pop_cancel, false);
    pop_hidden(s_pop_kb_btn, false);
    pop_hidden(s_pop_hint, true);
}

static void pop_save(void)
{
    if (s_pop_cat == POP_HR) {
        g_thresholds.hr_high = (int)s_pop_vals[0];
        g_thresholds.hr_low  = (int)s_pop_vals[1];
    } else if (s_pop_cat == POP_SPO2) {
        g_thresholds.spo2_low = (int)s_pop_vals[0];
    } else if (s_pop_cat == POP_TEMP) {
        g_thresholds.temp_high = s_pop_vals[0];
        g_thresholds.temp_low  = s_pop_vals[1];
        s_hum_high = s_pop_vals[2];
        s_hum_low  = s_pop_vals[3];
    } else if (s_pop_cat == POP_SLEEP) {
        s_sleep_thr_hours = s_pop_vals[0];
        sleep_thr_save();     /* 这个值不在 AlertThresholds 里，单独存 */
    } else if (s_pop_cat == POP_EXERCISE) {
        s_exercise_thr_steps = (int)s_pop_vals[0];
    }
    Alert_Save();
}

static void pop_btn_cb(lv_event_t *e)
{
    int act = (int)(intptr_t)lv_event_get_user_data(e);

    /* 取消在任何分类下都要能关掉弹窗（包括“暂无阈值”的分类） */
    if (act == 5) {
        if (s_pop_editing)
            pop_edit_stop(false);      /* 键盘开着也一并收起，输入内容丢弃 */
        pop_hidden(s_pop_back, true);
        return;
    }

    if (s_pop_cat == POP_NONE)
        return;

    const ThrMeta *m = &s_pop_meta[s_pop_idx];
    float v = s_pop_vals[s_pop_idx];

    switch (act) {
    case 0:  /* 上一项 */
        s_pop_idx = (s_pop_idx + s_pop_count - 1) % s_pop_count;
        break;
    case 1:  /* 下一项 */
        s_pop_idx = (s_pop_idx + 1) % s_pop_count;
        break;
    case 2:  /* 减 */
        v -= m->step;
        if (v < m->min) v = m->min;
        s_pop_vals[s_pop_idx] = m->is_int ? (float)(int)v : v;
        break;
    case 3:  /* 加 */
        v += m->step;
        if (v > m->max) v = m->max;
        s_pop_vals[s_pop_idx] = m->is_int ? (float)(int)v : v;
        break;
    case 4:  /* 保存 */
        if (s_pop_editing)
            pop_edit_stop(true);       /* 键盘还开着就直接保存：先把输入框里的值收进来 */
        pop_save();
        pop_hidden(s_pop_back, true);
        return;
    default:
        return;
    }
    pop_refresh();
}

static lv_obj_t *pop_make_btn(lv_obj_t *parent, const char *txt, int x, int y, int w, int h, int act)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(b, lv_color_hex(SHEZHI_SEL_COLOR), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(b, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(l, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(l);

    lv_obj_add_event_cb(b, pop_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)act);
    return b;
}

/* ---------------- 阈值键盘输入 ----------------
 * 点「数值」或右边的键盘图标 → 弹出数字键盘，直接敲数，比 +/- 一格一格点快得多。
 * 键盘是全局共用的（sim_kb_get），它比弹窗早创建，所以显示时必须 move_foreground
 * 提到最上层，否则会被弹窗的遮罩盖住、点不动。 */
static void pop_edit_apply(void)
{
    if (s_pop_meta == NULL || s_pop_count <= 0 || s_pop_ta == NULL)
        return;

    const ThrMeta *m = &s_pop_meta[s_pop_idx];
    const char *t = lv_textarea_get_text(s_pop_ta);
    float v = s_pop_vals[s_pop_idx];

    /* 只接受真数字：空串、"."、"abc" 一律当没改 */
    if (t != NULL && t[0] != '\0' && t[0] != '.') {
        float parsed = (float)atof(t);
        if (parsed > 0.0001f)
            v = parsed;
    }

    if (v < m->min) v = m->min;
    if (v > m->max) v = m->max;
    if (m->is_int)
        v = (float)(int)(v + 0.5f);
    else
        v = roundf(v * 10.0f) / 10.0f;   /* 温度这类保留 1 位小数 */

    s_pop_vals[s_pop_idx] = v;
}

static void pop_edit_stop(bool apply)
{
    if (!s_pop_editing)
        return;
    s_pop_editing = false;

    if (apply)
        pop_edit_apply();

    lv_obj_t *kb = sim_kb_get();
    if (kb != NULL) {
        lv_keyboard_set_textarea(kb, NULL);
        lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    }

    if (s_pop_ta != NULL && lv_obj_is_valid(s_pop_ta))
        lv_obj_add_flag(s_pop_ta, LV_OBJ_FLAG_HIDDEN);

    if (s_pop_back != NULL && lv_obj_is_valid(s_pop_back))
        lv_obj_move_foreground(s_pop_back);   /* 弹窗重新压回键盘上面 */

    pop_refresh();                            /* 数值/按钮恢复常态显示 */
}

static void pop_edit_start(void)
{
    if (s_pop_cat == POP_NONE || s_pop_meta == NULL || s_pop_count <= 0)
        return;
    if (s_pop_back == NULL || lv_obj_has_flag(s_pop_back, LV_OBJ_FLAG_HIDDEN))
        return;
    if (s_pop_ta == NULL || s_pop_editing)
        return;

    lv_obj_t *kb = sim_kb_get();
    if (kb == NULL)
        return;

    const ThrMeta *m = &s_pop_meta[s_pop_idx];
    char buf[16];
    if (m->is_int)
        snprintf(buf, sizeof(buf), "%d", (int)s_pop_vals[s_pop_idx]);
    else
        snprintf(buf, sizeof(buf), "%.1f", (double)s_pop_vals[s_pop_idx]);

    lv_textarea_set_text(s_pop_ta, buf);
    lv_obj_remove_flag(s_pop_ta, LV_OBJ_FLAG_HIDDEN);
    pop_hidden(s_pop_val, true);

    /* 键盘占屏幕下半部分：把下面那排按钮全藏掉，避免隔着键盘误触 */
    pop_hidden(s_pop_nav[0], true);
    pop_hidden(s_pop_nav[1], true);
    pop_hidden(s_pop_pm[0], true);
    pop_hidden(s_pop_pm[1], true);
    pop_hidden(s_pop_save, true);
    pop_hidden(s_pop_cancel, true);
    pop_hidden(s_pop_kb_btn, true);

    s_pop_editing = true;
    lv_keyboard_set_textarea(kb, s_pop_ta);
    lv_obj_remove_flag(kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(kb);
}

static void pop_val_click_cb(lv_event_t *e)
{
    (void)e;
    pop_edit_start();
}

/* 键盘上的「确认 / 取消」会转成 READY / CANCEL 发给输入框 */
static void pop_ta_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if (code == LV_EVENT_READY)
        pop_edit_stop(true);       /* 确认：解析并写回 s_pop_vals */
    else if (code == LV_EVENT_CANCEL)
        pop_edit_stop(false);      /* 取消：丢弃这次输入 */
    else if (code == LV_EVENT_CLICKED && !s_pop_editing)
        pop_edit_start();
}

/* 右上角喇叭：试听报警音（不弹窗、不写阈值），用来确认蜂鸣器硬件是否正常 */
static void pop_test_cb(lv_event_t *e)
{
    (void)e;
    Buzzer_TestAlert();
}

static void pop_create(void)
{
    if (s_pop_back != NULL)
        return;

    /* 半透明遮罩：挡住下层屏幕的点击和拖拽 */
    s_pop_back = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_pop_back, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_pop_back, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_pop_back, 120, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_pop_back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_pop_back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_pop_back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_flag(s_pop_back, LV_OBJ_FLAG_HIDDEN);

    /* 白色面板 */
    lv_obj_t *panel = lv_obj_create(s_pop_back);
    lv_obj_set_size(panel, 226, 216);
    lv_obj_center(panel);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(panel, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(panel, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(panel, LV_DIR_NONE);

    lv_obj_t *title = lv_label_create(panel);
    lv_label_set_text(title, "预警设置");
    lv_obj_set_style_text_font(title, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(title, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 8);

    /* 右上角喇叭：试听报警音。蜂鸣器不响时先用它验证硬件，避免直接怀疑代码。 */
    s_pop_test = lv_button_create(panel);
    lv_obj_set_pos(s_pop_test, 186, 4);
    lv_obj_set_size(s_pop_test, 32, 28);
    lv_obj_set_style_radius(s_pop_test, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_pop_test, lv_color_hex(0xeaf4ff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_pop_test, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_pop_test, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_pop_test, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(s_pop_test, pop_test_cb, LV_EVENT_CLICKED, NULL);
    {
        lv_obj_t *tl = lv_label_create(s_pop_test);
        lv_label_set_text(tl, LV_SYMBOL_VOLUME_MAX);
        lv_obj_set_style_text_font(tl, &lv_font_montserrat_16, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(tl, lv_color_hex(0x19a5ff), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(tl);
    }

    s_pop_name = lv_label_create(panel);
    lv_label_set_text(s_pop_name, "-");
    lv_obj_set_style_text_font(s_pop_name, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pop_name, lv_color_hex(0x19a5ff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(s_pop_name, LV_ALIGN_TOP_MID, 0, 34);

    s_pop_val = lv_label_create(panel);
    lv_label_set_text(s_pop_val, "-");
    lv_obj_set_style_text_font(s_pop_val, &lv_font_montserrat_28, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pop_val, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(s_pop_val, LV_ALIGN_TOP_MID, 0, 54);
    /* 数值本身也能点：和右边的键盘图标一个作用 */
    lv_obj_add_flag(s_pop_val, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_pop_val, pop_val_click_cb, LV_EVENT_CLICKED, NULL);

    /* 数值右侧的键盘图标：点它直接弹键盘输入阈值（不用 +/- 一下一下点） */
    s_pop_kb_btn = lv_button_create(panel);
    lv_obj_set_pos(s_pop_kb_btn, 176, 52);
    lv_obj_set_size(s_pop_kb_btn, 32, 32);
    lv_obj_set_style_radius(s_pop_kb_btn, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_pop_kb_btn, lv_color_hex(0xeaf4ff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_pop_kb_btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_pop_kb_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_pop_kb_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(s_pop_kb_btn, pop_val_click_cb, LV_EVENT_CLICKED, NULL);
    {
        lv_obj_t *kl = lv_label_create(s_pop_kb_btn);
        lv_label_set_text(kl, LV_SYMBOL_KEYBOARD);
        lv_obj_set_style_text_font(kl, &lv_font_montserrat_16, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(kl, lv_color_hex(0x19a5ff), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(kl);
    }

    /* 键盘输入框：和数值标签同位置，编辑时才显示 */
    s_pop_ta = lv_textarea_create(panel);
    lv_obj_set_size(s_pop_ta, 132, 42);
    lv_obj_align(s_pop_ta, LV_ALIGN_TOP_MID, 0, 48);
    lv_textarea_set_one_line(s_pop_ta, true);
    lv_textarea_set_max_length(s_pop_ta, 6);
    lv_textarea_set_accepted_chars(s_pop_ta, "0123456789.");
    lv_textarea_set_text(s_pop_ta, "");
    lv_obj_set_style_text_font(s_pop_ta, &lv_font_montserrat_28, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(s_pop_ta, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pop_ta, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_pop_ta, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_pop_ta, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_pop_ta, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_pop_ta, lv_color_hex(0x19a5ff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_pop_ta, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_pop_ta, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_flag(s_pop_ta, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_pop_ta, pop_ta_event_cb, LV_EVENT_ALL, NULL);

    s_pop_unit = lv_label_create(panel);
    lv_label_set_text(s_pop_unit, "");
    lv_obj_set_style_text_font(s_pop_unit, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pop_unit, lv_color_hex(0x909090), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(s_pop_unit, LV_ALIGN_TOP_MID, 0, 94);

    s_pop_hint = lv_label_create(panel);
    lv_label_set_text(s_pop_hint, "暂无预警阈值");
    lv_obj_set_style_text_font(s_pop_hint, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pop_hint, lv_color_hex(0x909090), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(s_pop_hint, LV_ALIGN_TOP_MID, 0, 80);

    s_pop_nav[0] = pop_make_btn(panel, "<", 10, 106, 36, 32, 0);
    s_pop_nav[1] = pop_make_btn(panel, ">", 180, 106, 36, 32, 1);
    s_pop_pm[0]  = pop_make_btn(panel, "-", 32, 146, 74, 32, 2);
    s_pop_pm[1]  = pop_make_btn(panel, "+", 120, 146, 74, 32, 3);

    s_pop_cancel = pop_make_btn(panel, "取消", 16, 180, 92, 30, 5);
    s_pop_save = pop_make_btn(panel, "保存", 118, 180, 92, 30, 4);
    lv_obj_set_style_bg_color(s_pop_cancel, lv_color_hex(0x9e9e9e), LV_PART_MAIN | LV_STATE_DEFAULT);
}

static void popup_open(int cat)
{
    pop_create();
    pop_edit_stop(false);   /* 上次若停在键盘输入态，先收干净再重开 */

    s_pop_cat = cat;
    s_pop_idx = 0;

    if (cat == POP_HR) {
        s_pop_meta = s_thr_hr;
        s_pop_count = 2;
        s_pop_vals[0] = (float)g_thresholds.hr_high;
        s_pop_vals[1] = (float)g_thresholds.hr_low;
    } else if (cat == POP_SPO2) {
        s_pop_meta = s_thr_spo2;
        s_pop_count = 1;
        s_pop_vals[0] = (float)g_thresholds.spo2_low;
    } else if (cat == POP_TEMP) {
        s_pop_meta = s_thr_temp;
        s_pop_count = 4;
        s_pop_vals[0] = g_thresholds.temp_high;
        s_pop_vals[1] = g_thresholds.temp_low;
        s_pop_vals[2] = s_hum_high;
        s_pop_vals[3] = s_hum_low;
    } else if (cat == POP_SLEEP) {
        s_pop_meta = s_thr_sleep;
        s_pop_count = 1;
        s_pop_vals[0] = s_sleep_thr_hours;
    } else if (cat == POP_EXERCISE) {
        s_pop_meta = s_thr_exercise;
        s_pop_count = 1;
        s_pop_vals[0] = (float)s_exercise_thr_steps;
    } else {
        s_pop_meta = NULL;
        s_pop_count = 0;
    }

    pop_refresh();
    lv_obj_remove_flag(s_pop_back, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_pop_back);
}

static void shezhi_icon_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    lv_obj_t *btn = lv_event_get_target(e);

    /* 子控件（图标上的空 label、文字标签）冒泡上来的点击不算，只认 5 个按钮本体 */
    if (btn != guider_ui.shezhi_imgbtn_1 && btn != guider_ui.shezhi_imgbtn_2 &&
        btn != guider_ui.shezhi_imgbtn_3 && btn != guider_ui.shezhi_imgbtn_4 &&
        btn != guider_ui.shezhi_imgbtn_5)
        return;

    /* 单选：用统一尺寸的选中框套在当前图标上 */
    shezhi_sel_show(btn);

    /* 按图标分类弹出对应的预警阈值 */
    int cat = POP_NONE;
    if (btn == guider_ui.shezhi_imgbtn_1)
        cat = POP_HR;
    else if (btn == guider_ui.shezhi_imgbtn_2)
        cat = POP_SPO2;
    else if (btn == guider_ui.shezhi_imgbtn_3)
        cat = POP_SLEEP;  /* 睡眠：睡眠时长下限 */
    else if (btn == guider_ui.shezhi_imgbtn_4)
        cat = POP_EXERCISE; /* 运动：运动时长下限 */
    else if (btn == guider_ui.shezhi_imgbtn_5)
        cat = POP_TEMP;   /* 体表温湿度：体温上下限，等温湿度传感器接上后可直接用 */
    popup_open(cat);
}

/* ---------- other 屏：血压/血糖手动输入 ---------- */
/* 真机没有血压/血糖传感器，这两项在本页手动填写；离开本页时写回 g_health，
 * 后续测量页/界面刷新会直接使用这两个值。 */
static lv_obj_t *s_other_patched;

static void other_load_values(void)
{
    char buf[32];

    if (guider_ui.other_ta_1 != NULL && lv_obj_is_valid(guider_ui.other_ta_1)) {
        /* 血压按 “收缩压/舒张压” 显示，默认 120/80 */
        if (g_health.bp_valid && g_health.systolic_bp > 0 && g_health.diastolic_bp > 0)
            snprintf(buf, sizeof(buf), "%d/%d", g_health.systolic_bp, g_health.diastolic_bp);
        else
            snprintf(buf, sizeof(buf), "120/80");
        lv_textarea_set_text(guider_ui.other_ta_1, buf);
    }

    if (guider_ui.other_ta_2 != NULL && lv_obj_is_valid(guider_ui.other_ta_2)) {
        if (g_health.bs_valid)
            snprintf(buf, sizeof(buf), "%.1f", (double)g_health.blood_sugar);
        else
            snprintf(buf, sizeof(buf), "5.6");
        lv_textarea_set_text(guider_ui.other_ta_2, buf);
    }
}

static void other_save_values(void)
{
    /* 页面即将销毁，先把键盘收起来并解除绑定，避免键盘指向已释放的输入框 */
    lv_obj_t *kb = sim_kb_get();
    lv_keyboard_set_textarea(kb, NULL);
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);

    if (guider_ui.other_ta_1 == NULL || !lv_obj_is_valid(guider_ui.other_ta_1))
        return;

    /* 血压：数字键盘只能输一个数，按收缩压保存；若粘贴了 "a/b" 形式则两个都更新 */
    int sbp = 0, dbp = 0;
    const char *t1 = lv_textarea_get_text(guider_ui.other_ta_1);
    if (t1 != NULL && sscanf(t1, "%d/%d", &sbp, &dbp) == 2 && sbp > 0 && dbp > 0) {
        g_health.systolic_bp = sbp;
        g_health.diastolic_bp = dbp;
        g_health.bp_valid = true;
    } else if (t1 != NULL && sscanf(t1, "%d", &sbp) == 1 && sbp > 0) {
        g_health.systolic_bp = sbp;
        g_health.bp_valid = (g_health.diastolic_bp > 0);
    }

    /* 血糖：数值大于 0 才接受 */
    const char *t2 = lv_textarea_get_text(guider_ui.other_ta_2);
    if (t2 != NULL) {
        float bs = (float)atof(t2);
        if (bs > 0.0f) {
            g_health.blood_sugar = bs;
            g_health.bs_valid = true;
        }
    }
}

static lv_obj_t *s_other_report_lbl;

/* “上报”：把手动填的血压/血糖写回 g_health，并立即发一帧到 OneNET。
 * 这两个值会一直沿用（周期上报不再被测量页清零），网页上也就一直显示，
 * 直到下次再点“上报”才更新。 */
static void other_report_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    other_save_values();   /* 输入框内容写回 g_health（同时收起键盘） */

    bool sent = IOT_Cloud_SetVitals(g_health.systolic_bp,
                                    g_health.diastolic_bp,
                                    g_health.blood_sugar);
    if (s_other_report_lbl != NULL && lv_obj_is_valid(s_other_report_lbl))
        lv_label_set_text(s_other_report_lbl, sent ? "已上报" : "未联网");
}

static void patch_other(void)
{
    lv_obj_t *scr = guider_ui.other;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (s_other_patched != NULL && !lv_obj_is_valid(s_other_patched))
        s_other_patched = NULL;
    if (scr == s_other_patched)
        return;

    /* 血压 / 血糖输入框：强制单行、禁止上下滚动，数字直接显示；点击仍可弹键盘修改 */
    lv_obj_t *tas[2] = { guider_ui.other_ta_1, guider_ui.other_ta_2 };
    for (int i = 0; i < 2; i++) {
        if (tas[i] == NULL || !lv_obj_is_valid(tas[i]))
            continue;
        lv_textarea_set_one_line(tas[i], true);                 /* 不再按上下滚动/换行 */
        lv_obj_set_scroll_dir(tas[i], LV_DIR_NONE);             /* 彻底关掉内部滚动 */
        lv_obj_set_scrollbar_mode(tas[i], LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_style_pad_top(tas[i], 3, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_bottom(tas[i], 3, LV_PART_MAIN | LV_STATE_DEFAULT);

        /* 光标：默认主题里看不到，改成蓝色方块 + 白字，并让它闪烁。
         * 打开 click_pos：点文字哪个位置，光标就落在哪个位置（不强制跳到末尾）。 */
        lv_obj_set_style_bg_color(tas[i], lv_color_hex(0x2195f6), LV_PART_CURSOR | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(tas[i], 255, LV_PART_CURSOR | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(tas[i], lv_color_white(), LV_PART_CURSOR | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(tas[i], 0, LV_PART_CURSOR | LV_STATE_DEFAULT);
        lv_obj_set_style_radius(tas[i], 2, LV_PART_CURSOR | LV_STATE_DEFAULT);
        lv_obj_set_style_anim_duration(tas[i], 600, LV_PART_CURSOR | LV_STATE_DEFAULT);
        lv_textarea_set_cursor_click_pos(tas[i], true);
    }

    other_load_values();   /* 每次新建屏幕，用当前 g_health 回填输入框 */

    /* “上报”按钮：放在血压/血糖输入框下方，点一下就把这两个值发到云端并一直保持 */
    s_other_report_lbl = NULL;
    lv_obj_t *rep = lv_button_create(scr);
    lv_obj_set_pos(rep, 60, 208);
    lv_obj_set_size(rep, 120, 36);
    lv_obj_set_style_bg_color(rep, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(rep, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(rep, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(rep, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(rep, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(rep, other_report_btn_cb, LV_EVENT_CLICKED, NULL);

    s_other_report_lbl = lv_label_create(rep);
    lv_label_set_text(s_other_report_lbl, "上报");
    lv_obj_set_style_text_font(s_other_report_lbl, &lv_font_zi16_report, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_other_report_lbl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(s_other_report_lbl);

    s_other_patched = scr;
}

/* ---------- 网页文字消息弹窗 ---------- */
/* 云端把文字下发到 MQTT 命令 topic，这里先在缓冲里存好，由 LVGL 定时器
 * 在 GUI 线程里统一亮屏 + 弹窗，避免跨线程操作 LVGL。 */
#define MSG_TEXT_MAX 2048
static char      s_msg_text[MSG_TEXT_MAX];
static volatile bool s_msg_pending;
static lv_obj_t *s_msg_popup;
static lv_obj_t *s_msg_lbl;

/* 文字 + 图片消息：两块 PSRAM 缓冲做前后台，HTTP 写后台、界面读前台，
 * 换消息时不闪。图片固定 LV_MSG_IMG_W × LV_MSG_IMG_H 的 RGB565。 */
static uint8_t  *s_msg_img[2];
static volatile int  s_msg_img_front;   /* MQTT/HTTP 任务会改，界面任务读 */
static volatile bool s_msg_has_img;
static lv_obj_t *s_msg_img_obj;
static lv_image_dsc_t s_msg_img_dsc;

static void msg_popup_close_cb(lv_event_t *e)
{
    (void)e;
    if (s_msg_popup != NULL && lv_obj_is_valid(s_msg_popup))
        lv_obj_delete(s_msg_popup);
    s_msg_popup = NULL;
    s_msg_lbl = NULL;
    s_msg_img_obj = NULL;
}

static void msg_popup_update(void)
{
    if (s_msg_popup == NULL || !lv_obj_is_valid(s_msg_popup)) {
        s_msg_popup = lv_obj_create(lv_layer_top());
        lv_obj_set_size(s_msg_popup, 216, 242);
        lv_obj_center(s_msg_popup);
        lv_obj_set_scrollbar_mode(s_msg_popup, LV_SCROLLBAR_MODE_OFF);
        lv_obj_remove_flag(s_msg_popup, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(s_msg_popup, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(s_msg_popup, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(s_msg_popup, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_radius(s_msg_popup, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(s_msg_popup, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_opa(s_msg_popup, 90, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_all(s_msg_popup, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

        lv_obj_t *title = lv_label_create(s_msg_popup);
        lv_label_set_text(title, "手机消息");
        lv_obj_set_style_text_font(title, &lv_font_zi20_msg, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(title, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_pos(title, 14, 10);

        /* 可上下滑动的正文区域 */
        lv_obj_t *body = lv_obj_create(s_msg_popup);
        lv_obj_set_pos(body, 12, 40);
        lv_obj_set_size(body, 192, 148);
        lv_obj_set_style_bg_color(body, lv_color_hex(0xf8fafc), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(body, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(body, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_color(body, lv_color_hex(0xe8edf4), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_radius(body, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_all(body, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_scroll_dir(body, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);

        s_msg_lbl = lv_label_create(body);
        lv_label_set_long_mode(s_msg_lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(s_msg_lbl, LV_PCT(100));
        lv_obj_set_style_text_font(s_msg_lbl, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(s_msg_lbl, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_line_space(s_msg_lbl, 4, LV_PART_MAIN | LV_STATE_DEFAULT);

        lv_obj_t *btn = lv_button_create(s_msg_popup);
        lv_obj_set_size(btn, 120, 36);
        lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -10);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_radius(btn, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_add_event_cb(btn, msg_popup_close_cb, LV_EVENT_CLICKED, NULL);

        lv_obj_t *bl = lv_label_create(btn);
        lv_label_set_text(bl, "关闭");
        lv_obj_set_style_text_font(bl, &lv_font_zi20_msg, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(bl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(bl);
    } else {
        lv_obj_move_foreground(s_msg_popup);
    }

    if (s_msg_lbl != NULL && lv_obj_is_valid(s_msg_lbl)) {
        lv_label_set_text(s_msg_lbl, s_msg_text);

        /* 文字在上、图片在下：按文字量出来的高度把图片摆到它下面 */
        lv_obj_update_layout(s_msg_lbl);
        lv_coord_t lh = lv_obj_get_height(s_msg_lbl);
        if (lh < 20)
            lh = 20;

        if (s_msg_has_img && s_msg_img[s_msg_img_front] != NULL) {
            if (s_msg_img_obj == NULL || !lv_obj_is_valid(s_msg_img_obj)) {
                s_msg_img_obj = lv_image_create(lv_obj_get_parent(s_msg_lbl));
                lv_obj_remove_flag(s_msg_img_obj, LV_OBJ_FLAG_CLICKABLE);
            }
            s_msg_img_dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
            s_msg_img_dsc.header.cf     = LV_COLOR_FORMAT_RGB565;
            s_msg_img_dsc.header.flags  = 0;
            s_msg_img_dsc.header.w      = LV_MSG_IMG_W;
            s_msg_img_dsc.header.h      = LV_MSG_IMG_H;
            s_msg_img_dsc.header.stride = LV_MSG_IMG_W * 2;
            s_msg_img_dsc.data_size     = LV_MSG_IMG_BYTES;
            s_msg_img_dsc.data          = s_msg_img[s_msg_img_front];

            lv_image_set_src(s_msg_img_obj, &s_msg_img_dsc);
            lv_obj_set_pos(s_msg_img_obj, 8, lh + 8);   /* 正文内容宽 176，160 宽居中 */
            lv_obj_remove_flag(s_msg_img_obj, LV_OBJ_FLAG_HIDDEN);
        } else if (s_msg_img_obj != NULL && lv_obj_is_valid(s_msg_img_obj)) {
            lv_obj_add_flag(s_msg_img_obj, LV_OBJ_FLAG_HIDDEN);
        }

        lv_obj_scroll_to_y(lv_obj_get_parent(s_msg_lbl), 0, LV_ANIM_OFF);
    }
}

/* 每 100ms 在 LVGL 线程检查一次：有消息就先亮屏，再弹窗 */
static void msg_poll_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_msg_pending)
        return;
    s_msg_pending = false;

    if (s_screen_off)
        lv_ui_toggle_display();   /* 息屏时先唤醒，再显示消息 */
    hide_kb_now();
    msg_popup_update();
}

/* 由 MQTT 任务调用：只拷贝文本，LVGL 侧定时器负责真正显示 */
void lv_ui_show_message(const char *text)
{
    if (text == NULL)
        return;
    size_t n = strlen(text);
    if (n >= MSG_TEXT_MAX)
        n = MSG_TEXT_MAX - 1;
    memcpy(s_msg_text, text, n);
    s_msg_text[n] = '\0';
    s_msg_has_img = false;          /* 纯文字：把上一条的图片收起来 */
    s_msg_pending = true;
}

/* 图片后台缓冲：HTTP 任务拿到后直接往里写 LV_MSG_IMG_BYTES 字节。
 * 两块轮换，写的时候界面那块不动，不会闪/撕裂。 */
uint8_t *lv_ui_msg_image_back(int *out_bytes)
{
    if (out_bytes != NULL)
        *out_bytes = 0;

    for (int i = 0; i < 2; i++) {
        if (s_msg_img[i] == NULL)
            s_msg_img[i] = (uint8_t *)heap_caps_malloc(LV_MSG_IMG_BYTES,
                                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_msg_img[i] == NULL) {
            ESP_LOGE("msg", "图片缓冲分配失败（PSRAM 不足）");
            return NULL;
        }
    }

    if (out_bytes != NULL)
        *out_bytes = LV_MSG_IMG_BYTES;
    return s_msg_img[s_msg_img_front ^ 1];
}

/* 由 HTTP 任务调用：文字 + 刚写进后台缓冲的图片一起弹窗 */
void lv_ui_show_message_image(const char *text)
{
    if (text == NULL)
        text = "";

    size_t n = strlen(text);
    if (n >= MSG_TEXT_MAX)
        n = MSG_TEXT_MAX - 1;
    memcpy(s_msg_text, text, n);
    s_msg_text[n] = '\0';

    s_msg_img_front ^= 1;                                  /* 后台那块刚写完，切到前台 */
    s_msg_has_img = (s_msg_img[s_msg_img_front] != NULL);
    s_msg_pending = true;
}

/* ---------- 首页：星期 / 电池 / 日期三行错开 ---------- */
/* 设计里“星期五”(y=4) 和电池百分比(y=22) 挤在右上角，真机上会压在一起；
 * 这里把电池整体下移一行、日期再往下让开，三行互不重叠。 */
static lv_obj_t *s_home_patched;
static bool s_wifi_icon_on;
static int  s_home_temp_c = -999;   /* 首页温度已写入的整数值（-999=还没写） */
static int  s_home_hum_p  = -999;   /* 首页湿度已写入的整数值 */
static char s_home_date[48];        /* 首页已写入的日期文字（换屏后清空强制重写） */
static char s_home_week[16];        /* 首页已写入的星期文字 */
static char s_home_bat[16];         /* 首页已写入的电量文字 */
/* 心率/血氧数值 span 上次写入缓存。
 *
 * 原来只存了「一个」span 指针，但 lv_ui_refresh_all() 每帧要依次刷新心率和血氧两个 span：
 *   第 1 次调用写心率 → 缓存 = 心率 span
 *   第 2 次调用写血氧 → span 不匹配 → 重写，缓存 = 血氧 span
 *   下一帧第 1 次调用又发现缓存是血氧 → 再重写心率……
 * 两个槽位互相把对方的缓存冲掉，缓存实际从未命中，等于每 4ms 就对两个 span 各做一次
 * lv_span_set_text + lv_spangroup_refr_mode（整段文字重新排版），250Hz 白白重排。
 * 改成按 span 指针分槽后，值不变时才是真的空调用。 */
#define MEAS_SPAN_SLOTS 2
static lv_span_t *s_meas_span_slot[MEAS_SPAN_SLOTS];
static char       s_meas_span_slot_txt[MEAS_SPAN_SLOTS][32];
static bool       s_meas_span_slot_font[MEAS_SPAN_SLOTS];

/* 心率/血氧屏重建时整表清空：旧 span 指针可能被堆复用，必须强制重写一次 */
static void meas_span_cache_clear(void)
{
    for (int i = 0; i < MEAS_SPAN_SLOTS; i++) {
        s_meas_span_slot[i] = NULL;
        s_meas_span_slot_txt[i][0] = '\0';
        s_meas_span_slot_font[i] = false;
    }
}

/* 心率/血氧页补丁状态（数值 span 与按钮由 patch_xinlv/patch_xueyang 建） */
static lv_obj_t   *s_xinlv_patched;
static lv_obj_t   *s_xueyang_patched;

static void patch_home(void)
{
    lv_obj_t *scr = guider_ui.Home;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (s_home_patched != NULL && !lv_obj_is_valid(s_home_patched))
        s_home_patched = NULL;
    if (scr == s_home_patched)
        return;

    if (lv_obj_is_valid(guider_ui.Home_spangroup_5))
        lv_obj_set_pos(guider_ui.Home_spangroup_5, 172, 14);   /* 星期：顶上靠右 */
    if (lv_obj_is_valid(guider_ui.Home_img_1))
        lv_obj_set_pos(guider_ui.Home_img_1, 134, 40);         /* 电池图标：下一行左边 */
    if (lv_obj_is_valid(guider_ui.Home_spangroup_1))
        lv_obj_set_pos(guider_ui.Home_spangroup_1, 178, 40);   /* 电量百分比：紧跟图标 */
    if (lv_obj_is_valid(guider_ui.Home_spangroup_6))
        lv_obj_set_pos(guider_ui.Home_spangroup_6, 56, 68);    /* 日期：再往下，避开电池 */

    /* 时钟显示错乱修复（2026-11-05）：
     * 设计稿把时钟 label 定成 198×62，但 50px 字体下 "00:44:00" 实际约 217px 宽，
     * LVGL 默认 LONG_WRAP 会把它换行，秒位被挤到第二行、又被 62px 高度裁掉，
     * 于是表盘上只剩 "00:44:"（秒空白）。数字宽度不齐，"1" 窄、"0/8/9" 宽，
     * 所以是"有时候"出现。这里把 label 拉到全屏宽 + 禁止换行 + 居中，彻底根治。 */
    if (lv_obj_is_valid(guider_ui.Home_digital_clock_1)) {
        lv_obj_set_pos(guider_ui.Home_digital_clock_1, 0, 96);
        lv_obj_set_width(guider_ui.Home_digital_clock_1, LV_PCT(100));
        lv_label_set_long_mode(guider_ui.Home_digital_clock_1, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(guider_ui.Home_digital_clock_1, LV_TEXT_ALIGN_CENTER,
                                    LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    /* 底部"体表温湿度："标题错乱修复（2026-11-05）：
     * spangroup_4 尺寸 109×15，但"体表温湿度："6 个汉字 18px 字约 126px，
     * LV_SPAN_OVERFLOW_CLIP 会把最后一个字裁掉、再叠加 BREAK 换行就叠字了。
     * 拉宽到能完整放下这 6 个字 + 冒号。 */
    if (lv_obj_is_valid(guider_ui.Home_spangroup_4)) {
        lv_obj_set_width(guider_ui.Home_spangroup_4, 132);
        lv_spangroup_set_overflow(guider_ui.Home_spangroup_4, LV_SPAN_OVERFLOW_ELLIPSIS);
    }

    /* 首页文字统一上色（时钟、日期、星期、电量、温湿度）：
     * 颜色取自网页下发的自定义值，没设过才是设计稿的黑；
     * 这里先写一遍，避免新屏先刷黑再被 Wallpaper_ApplyNow() 改回来时闪一下 */
    const lv_color_t home_fg = lv_color_hex(Wallpaper_TextColor());
    if (lv_obj_is_valid(guider_ui.Home_digital_clock_1))
        lv_obj_set_style_text_color(guider_ui.Home_digital_clock_1, home_fg,
                                    LV_PART_MAIN | LV_STATE_DEFAULT);
    {
        lv_span_t *hs[6] = {
            guider_ui.Home_spangroup_1_span, guider_ui.Home_spangroup_2_span,
            guider_ui.Home_spangroup_3_span, guider_ui.Home_spangroup_4_span,
            guider_ui.Home_spangroup_5_span, guider_ui.Home_spangroup_6_span,
        };
        for (int i = 0; i < 6; i++) {
            if (hs[i] != NULL)
                lv_style_set_text_color(lv_span_get_style(hs[i]), home_fg);
        }
        for (int i = 0; i < 6; i++) {
            lv_obj_t *g = (i == 0 ? guider_ui.Home_spangroup_1 :
                           i == 1 ? guider_ui.Home_spangroup_2 :
                           i == 2 ? guider_ui.Home_spangroup_3 :
                           i == 3 ? guider_ui.Home_spangroup_4 :
                           i == 4 ? guider_ui.Home_spangroup_5 :
                                    guider_ui.Home_spangroup_6);
            if (g != NULL && lv_obj_is_valid(g))
                lv_spangroup_refr_mode(g);
        }
    }

    /* 星期几要动态改（设计稿子集字库里没有一~六），换成同字体的 16px 平滑小字库 */
    if (lv_obj_is_valid(guider_ui.Home_spangroup_5) && guider_ui.Home_spangroup_5_span != NULL) {
        lv_style_set_text_font(lv_span_get_style(guider_ui.Home_spangroup_5_span), &lv_font_zi16_ui);
        lv_spangroup_refr_mode(guider_ui.Home_spangroup_5);
    }

    /* 首页 WiFi 图标：只有连上 WiFi 才显示（默认射频关闭，所以平时不显示） */
    if (lv_obj_is_valid(guider_ui.Home_img_2)) {
        s_wifi_icon_on = IOT_Wifi_IsConnected();
        if (s_wifi_icon_on)
            lv_obj_remove_flag(guider_ui.Home_img_2, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_add_flag(guider_ui.Home_img_2, LV_OBJ_FLAG_HIDDEN);
    }

    /* 首页温湿度/日期/星期/电量：新屏幕都是设计稿默认值，清缓存让 home_refresh 立刻重写 */
    s_home_temp_c = -999;
    s_home_hum_p = -999;
    s_home_date[0] = '\0';
    s_home_week[0] = '\0';
    s_home_bat[0] = '\0';

    s_home_patched = scr;
}

/* 首页状态一次性刷新：时钟、日期/星期、温湿度、WiFi 图标。
 * 切屏回来时立即调用一次，避免新屏先显示设计稿默认值，等 1s 定时器才跳回真实值。 */
static void home_refresh(void)
{
    lv_obj_t *home = guider_ui.Home;
    if (home == NULL || !lv_obj_is_valid(home))
        return;

    /* 时钟：生成代码里初始文本是 11:25:50，这里用系统时间立刻覆盖 */
    Home_digital_clock_1_timer(NULL);

    if (lv_obj_is_valid(guider_ui.Home_img_2)) {
        bool on = IOT_Wifi_IsConnected();
        if (on != s_wifi_icon_on) {
            s_wifi_icon_on = on;
            if (on)
                lv_obj_remove_flag(guider_ui.Home_img_2, LV_OBJ_FLAG_HIDDEN);
            else
                lv_obj_add_flag(guider_ui.Home_img_2, LV_OBJ_FLAG_HIDDEN);
        }
    }

    /* 首页体表温湿度：用 AHT20 实测值（原来这里是设计稿里的 30℃ / 70% 死值） */
    if (guider_ui.Home_spangroup_3_span != NULL) {
        int v = g_health.temp_valid ? (int)(g_health.body_temp + 0.5f) : 0;
        if (v != s_home_temp_c) {
            char buf[16];
            snprintf(buf, sizeof(buf), "%d℃", v);
            s_home_temp_c = v;
            lv_span_set_text(guider_ui.Home_spangroup_3_span, buf);
            lv_spangroup_refr_mode(guider_ui.Home_spangroup_3);
        }
    }
    if (guider_ui.Home_spangroup_2_span != NULL) {
        int v = g_health.hum_valid ? (int)(g_health.humidity + 0.5f) : 0;
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        if (v != s_home_hum_p) {
            char buf[16];
            snprintf(buf, sizeof(buf), "%d%%", v);
            s_home_hum_p = v;
            lv_span_set_text(guider_ui.Home_spangroup_2_span, buf);
            lv_spangroup_refr_mode(guider_ui.Home_spangroup_2);
        }
    }

    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);

    if (guider_ui.Home_spangroup_6_span != NULL) {
        char buf[48];
        snprintf(buf, sizeof(buf), "%04d年%d月%d日", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
        if (strcmp(buf, s_home_date) != 0) {
            snprintf(s_home_date, sizeof(s_home_date), "%s", buf);
            lv_span_set_text(guider_ui.Home_spangroup_6_span, buf);
            lv_spangroup_refr_mode(guider_ui.Home_spangroup_6);
        }
    }

    static const char *s_wd[7] = { "日", "一", "二", "三", "四", "五", "六" };
    if (guider_ui.Home_spangroup_5_span != NULL && tmv.tm_wday >= 0 && tmv.tm_wday < 7) {
        char buf[16];
        snprintf(buf, sizeof(buf), "星期%s", s_wd[tmv.tm_wday]);
        if (strcmp(buf, s_home_week) != 0) {
            snprintf(s_home_week, sizeof(s_home_week), "%s", buf);
            lv_span_set_text(guider_ui.Home_spangroup_5_span, buf);
            lv_spangroup_refr_mode(guider_ui.Home_spangroup_5);
        }
    }

    /* 首页电量：接真实 ADC 估算值（原来设计稿写死 100%） */
    if (guider_ui.Home_spangroup_1_span != NULL) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%u%%", (unsigned)Battery_GetPercent());
        if (strcmp(buf, s_home_bat) != 0) {
            snprintf(s_home_bat, sizeof(s_home_bat), "%s", buf);
            lv_span_set_text(guider_ui.Home_spangroup_1_span, buf);
            lv_spangroup_refr_mode(guider_ui.Home_spangroup_1);
        }
    }
}

static void ui_home_status_timer(lv_timer_t *t)
{
    (void)t;
    /* 只有首页在前台时才需要每秒刷新 */
    if (guider_ui.Home == NULL || !lv_obj_is_valid(guider_ui.Home))
        return;
    if (lv_screen_active() != guider_ui.Home)
        return;
    home_refresh();
}

/* ---------- WiFi/亮度页：总开关联动 + 自动检测心率血氧 ---------- */
/* 开关打开 = 启动射频 + 用当前槽位保存的 SSID/密码连接；关闭 = 断开并停射频。 */
static lv_obj_t *s_wifiledk_patched;
static bool      s_wifi_sw_sync;    /* 程序改开关状态时为真：别让回调再触发一次连接 */

#define AUTO_INTERVAL_MS   (15u * 60u * 1000u)   /* 自动检测间隔：15 分钟 */
#define AUTO_NVS_NAMESPACE "cfg"
#define AUTO_NVS_KEY       "auto"

static bool      s_auto_on;         /* 自动检测心率/血氧开关 */
static lv_obj_t *s_auto_btn;        /* 按钮本体（颜色表示开关状态） */
static lv_obj_t *s_auto_lbl;        /* 按钮文字 */
static uint32_t  s_auto_next_ms;    /* 下一次自动检测的时刻（ms） */

static void auto_btn_apply(void)
{
    if (s_auto_btn == NULL || !lv_obj_is_valid(s_auto_btn))
        return;
    lv_obj_set_style_bg_color(s_auto_btn, lv_color_hex(s_auto_on ? 0x2195f6 : 0xe6e6e6),
                              LV_PART_MAIN | LV_STATE_DEFAULT);
    if (s_auto_lbl != NULL && lv_obj_is_valid(s_auto_lbl)) {
        lv_obj_set_style_text_color(s_auto_lbl,
                                    s_auto_on ? lv_color_white() : lv_color_hex(0x333333),
                                    LV_PART_MAIN | LV_STATE_DEFAULT);
    }
}

static void auto_save(void)
{
    nvs_handle_t h;
    if (nvs_open(AUTO_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_u8(h, AUTO_NVS_KEY, s_auto_on ? 1 : 0);
    nvs_commit(h);
    nvs_close(h);
}

static void auto_load(void)
{
    uint8_t v = 0;
    nvs_handle_t h;
    if (nvs_open(AUTO_NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, AUTO_NVS_KEY, &v) == ESP_OK)
            s_auto_on = (v != 0);
        nvs_close(h);
    }
    s_auto_next_ms = (uint32_t)xTaskGetTickCount() * (uint32_t)portTICK_PERIOD_MS + AUTO_INTERVAL_MS;
}

/* 点一下切换：蓝色=开，灰色=关；打开后从当前时刻重新数 15 分钟 */
static void auto_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    s_auto_on = !s_auto_on;
    if (s_auto_on)
        s_auto_next_ms = (uint32_t)xTaskGetTickCount() * (uint32_t)portTICK_PERIOD_MS; /* 打开就立刻测一次 */
    auto_btn_apply();
    auto_save();
}

/* 每秒检查一次：到点且没在测、也不在心率/血氧页时，启动一次自动检测 */
static void auto_meas_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_auto_on)
        return;
    if (g_health.measuring || g_health.auto_measuring)
        return;
    if (UI_GetPage() == PAGE_HR_SPO2)   /* 用户在心率/血氧页：手动优先，不自动开测 */
        return;

    uint32_t now = (uint32_t)xTaskGetTickCount() * (uint32_t)portTICK_PERIOD_MS;
    if ((int32_t)(now - s_auto_next_ms) >= 0) {
        s_auto_next_ms = now + AUTO_INTERVAL_MS;
        /* 自动检测对外表现和手动测一次完全一致：清旧值 → RUNNING（心率/血氧页会显示倒计时） */
        Health_SetMeasTarget(MEAS_TARGET_HR);   /* 自动检测只测心率（MAX30102 红+红外，12 秒） */
        Health_Reset();
        g_health.auto_result = false;
        UI_SetMeasState(MEAS_RUNNING);
        g_health.auto_measuring = true;   /* sensor_task 按心率流程跑 12s 后自动收尾 */
    }
}

static void wifiledk_sw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED)
        return;
    if (s_wifi_sw_sync)
        return;                                  /* 程序同步开关状态时别再触发连接 */
    lv_obj_t *sw = lv_event_get_target(e);
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);

    if (!on) {
        IOT_Wifi_Enable(false);
        return;
    }

    IOT_Wifi_ClearBootFailed();                  /* 手动打开就不该再挂着“未连接”提示 */
    /* 打开 WiFi 就走槽位轮询：先当前槽位（2 次），再 1→5 各 1 次；
     * 全失败会弹「未连接 WiFi」并关射频。不在这里 Enable，让轮询自己开。 */
    IOT_Wifi_AutoConnectFrom(s_wifi_slot);
}

/* ---------- 所有 WiFi 都连不上时的提示弹窗 ---------- */
/* 网络那边（iot_cloud）全部失败后会置 IOT_Wifi_BootFailed()，这里 500ms 轮询到就弹一次；
 * 点“关闭”清标志并销毁。弹窗挂 layer_top，任何页面都能看到。 */
static lv_obj_t *s_wifi_popup;

static void wifi_popup_close_cb(lv_event_t *e)
{
    (void)e;
    IOT_Wifi_ClearBootFailed();
    if (s_wifi_popup != NULL && lv_obj_is_valid(s_wifi_popup))
        lv_obj_del(s_wifi_popup);
    s_wifi_popup = NULL;
}

static void wifi_popup_show(void)
{
    lv_obj_t *p = lv_obj_create(lv_layer_top());
    s_wifi_popup = p;
    lv_obj_set_size(p, 204, 158);
    lv_obj_center(p);
    lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(p, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(p, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(p, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(p, 16, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_opa(p, 90, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *t = lv_label_create(p);
    lv_label_set_text(t, "未连接 WiFi");
    lv_obj_set_pos(t, 10, 14);
    lv_obj_set_size(t, 184, 26);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(t, &lv_font_zi18_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(t, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(t, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *b = lv_label_create(p);
    lv_label_set_text(b, "已保存的 WiFi 都没连上\n下滑进联网页可以重新选");
    lv_obj_set_pos(b, 12, 48);
    lv_obj_set_size(b, 180, 48);
    lv_label_set_long_mode(b, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(b, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(b, lv_color_hex(0x475569), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *btn = lv_button_create(p);
    lv_obj_set_pos(btn, 38, 106);
    lv_obj_set_size(btn, 128, 40);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(btn, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(btn, wifi_popup_close_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "关闭");
    lv_obj_set_style_text_font(bl, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(bl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(bl);

    lv_obj_move_foreground(p);
}

static void wifi_popup_poll_cb(lv_timer_t *t)
{
    (void)t;

    /* 弹窗开着的时候真连上了（用户去联网页手动连的）：自己消失 */
    if (s_wifi_popup != NULL && lv_obj_is_valid(s_wifi_popup)) {
        if (IOT_Wifi_IsConnected())
            wifi_popup_close_cb(NULL);
        return;
    }

    if (!IOT_Wifi_BootFailed())
        return;
    wifi_popup_show();
}

/* 亮度滑块：拖动时实时改 IO14 占空比，松手才写 NVS（避免频繁擦写） */
static void wifiledk_bright_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *sl = lv_event_get_target(e);
    if (sl == NULL)
        return;

    int v = (int)lv_slider_get_value(sl);
    if (v < 0) v = 0;
    if (v > 100) v = 100;

    if (code == LV_EVENT_VALUE_CHANGED) {
        LCD_SetBrightness((uint8_t)v);
    } else if (code == LV_EVENT_RELEASED) {
        LCD_Backlight_Save();
    }
}

static void patch_wifiledk(void)
{
    lv_obj_t *scr = guider_ui.wifiledk;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;

    /* 射频状态可能被网络那边改（所有 WiFi 都连不上会自动关射频、省电）：
     * 每次进来都让开关跟上真实状态，别出现“射频已关、开关还亮着” */
    if (lv_obj_is_valid(guider_ui.wifiledk_sw_1)) {
        bool en = IOT_Wifi_IsEnabled();
        bool on = lv_obj_has_state(guider_ui.wifiledk_sw_1, LV_STATE_CHECKED);
        if (en != on) {
            s_wifi_sw_sync = true;
            if (en)
                lv_obj_add_state(guider_ui.wifiledk_sw_1, LV_STATE_CHECKED);
            else
                lv_obj_remove_state(guider_ui.wifiledk_sw_1, LV_STATE_CHECKED);
            s_wifi_sw_sync = false;
        }
    }

    if (s_wifiledk_patched != NULL && !lv_obj_is_valid(s_wifiledk_patched))
        s_wifiledk_patched = NULL;
    if (scr == s_wifiledk_patched)
        return;

    if (lv_obj_is_valid(guider_ui.wifiledk_sw_1)) {
        /* 进页面时开关状态跟随射频真实状态 */
        if (IOT_Wifi_IsEnabled())
            lv_obj_add_state(guider_ui.wifiledk_sw_1, LV_STATE_CHECKED);
        else
            lv_obj_remove_state(guider_ui.wifiledk_sw_1, LV_STATE_CHECKED);
        lv_obj_add_event_cb(guider_ui.wifiledk_sw_1, wifiledk_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);
    }

    if (lv_obj_is_valid(guider_ui.wifiledk_slider_1)) {
        /* 滑块最低档抬到 5%，避免拖到最左直接看不见 */
        lv_slider_set_range(guider_ui.wifiledk_slider_1, 5, 100);
        lv_slider_set_value(guider_ui.wifiledk_slider_1, LCD_GetBrightness(), LV_ANIM_OFF);
        lv_obj_add_event_cb(guider_ui.wifiledk_slider_1, wifiledk_bright_cb, LV_EVENT_ALL, NULL);
    }

    /* 自动息屏开关：15 秒无操作关背光，触摸/抬腕即亮（状态存 NVS） */
    lv_obj_t *ab_lbl = lv_label_create(scr);
    lv_label_set_text(ab_lbl, "自动息屏");
    lv_obj_set_pos(ab_lbl, 24, 92);
    lv_obj_set_style_text_font(ab_lbl, &lv_font_zi22_autooff, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ab_lbl, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(ab_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    s_autoblank_sw = lv_switch_create(scr);
    lv_obj_set_pos(s_autoblank_sw, 165, 95);      /* 与上面 WiFi 开关同尺寸、右对齐 */
    lv_obj_set_size(s_autoblank_sw, 44, 20);
    lv_obj_set_style_bg_opa(s_autoblank_sw, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_autoblank_sw, lv_color_hex(0xd1d5db), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_autoblank_sw, lv_color_hex(0x2195f6), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s_autoblank_sw, lv_color_hex(0xffffff), LV_PART_KNOB | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_autoblank_sw, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    if (s_auto_blank)
        lv_obj_add_state(s_autoblank_sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_autoblank_sw, autoblank_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);

    /* 自动检测心率血氧开关：蓝色=开，灰色=关 */
    s_auto_btn = lv_button_create(scr);
    lv_obj_set_pos(s_auto_btn, 20, 214);
    lv_obj_set_size(s_auto_btn, 200, 34);
    lv_obj_set_style_bg_opa(s_auto_btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_auto_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_auto_btn, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_auto_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(s_auto_btn, auto_btn_cb, LV_EVENT_CLICKED, NULL);

    s_auto_lbl = lv_label_create(s_auto_btn);
    lv_label_set_text(s_auto_lbl, "自动检测心率血氧");
    lv_obj_set_style_text_font(s_auto_lbl, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(s_auto_lbl);
    auto_btn_apply();

    s_wifiledk_patched = scr;
}

/* ---------------- 心率/血氧页：开始/停止检测按钮 ---------------- */
static void meas_make_btn(lv_obj_t *scr, const char *txt, int x,
                          uint32_t bg, uint32_t fg, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(scr);
    lv_obj_set_pos(b, x, 14);
    lv_obj_set_size(b, 54, 24);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(b, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(b, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(l, lv_color_hex(fg), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(l);
}

/* ---------- "X 分钟前"：最后一次有效测量距今多久 ---------- */
static lv_obj_t *s_hr_ago_lbl;      /* 心率页 */
static lv_obj_t *s_spo2_ago_lbl;    /* 血氧页 */

static lv_obj_t *meas_make_ago_lbl(lv_obj_t *scr, int x, int y, int w)
{
    lv_obj_t *lbl = lv_label_create(scr);
    lv_label_set_text(lbl, "");
    lv_obj_set_pos(lbl, x, y);
    lv_obj_set_size(lbl, w, 18);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(lbl, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0x909090), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    return lbl;
}

/* 时间距离文案：
 *   <60 秒      → 空（刚测的是真实数据，不挂"0 分钟前"）
 *   <60 分钟    → "N分钟前"
 *   <24 小时    → "N小时前"
 *   ≥24 小时    → 空（数值那边也会一起清成 --） */
static void fmt_ago_text(char *buf, size_t len, uint32_t t)
{
    buf[0] = '\0';
    if (t == 0)
        return;
    uint32_t now = (uint32_t)time(NULL);
    if (now <= t)
        return;
    uint32_t mins = (now - t) / 60u;
    if (mins < 1)
        return;
    if (mins < 60) {
        snprintf(buf, len, "%u分钟前", (unsigned)mins);
        return;
    }
    uint32_t hours = mins / 60u;
    if (hours >= 24)
        return;                     /* 超过 24 小时：不显示 */
    snprintf(buf, len, "%u小时前", (unsigned)hours);
}

/* 数据是否还在 24 小时有效期内。0=从未测过也算无效。
 * 时间是 0 或未来（还没校时/被回拨）时先当有效，别把数据藏了。 */
static bool vital_fresh(uint32_t t)
{
    /* 时间戳 0 = 测过但当时还没校时：没法判断新旧，先当有效（调用方已保证值 > 0）。
     * 不能返回 false——那会把刚测到的数据直接藏成 "--"。 */
    if (t == 0)
        return true;
    uint32_t now = (uint32_t)time(NULL);
    /* 时间戳或当前时间明显没校准（早于 2020-01-01 = 1577836800）：
     * 没法判断新旧，先当有效，别把本来正常的数据藏成 "--"。 */
    if (t < 1577836800u || now < 1577836800u)
        return true;
    if (now <= t)
        return true;
    return (now - t) < (24u * 3600u);
}

/* 开始检测：复位旧值并进入测量态（传感器由 sensor_task 首次唤醒） */
static void meas_start_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    /* 从哪一页点的"开始"，就只测哪个指标。
     * 时长只是上限：心率最快 3.5s（绿光）/5s（红光）、血氧最快 9s，
     * 连续几次结果稳定就提前收尾，不再死等满 10s/20s。
     * 目标存在 health 模块内部，UI_SetPage 里的 Health_Reset() 不会清掉它。 */
    lv_obj_t *act = lv_screen_active();
    Health_SetMeasTarget((act == guider_ui.xueyang) ? MEAS_TARGET_SPO2 : MEAS_TARGET_HR);

    g_health.auto_measuring = false;   /* 手动优先：取消正在进行的自动检测 */
    g_health.auto_result = false;      /* 手动开始后不再显示上一次自动检测结果 */
    /* 注意：这里**不再**清空心率/血氧读数。
     * 测过就该一直有数据（配"X 分钟前"表示新旧），清掉会出现
     * "点一下别的指标的开始，另一个指标就没了"。
     * 新测量出结果时会自然覆盖旧值。 */
    UI_SetPage(PAGE_HR_SPO2);
}

/* 停止检测：停采样、保留最后读数、关传感器 */
static void meas_stop_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    g_health.measuring = false;
    g_health.auto_measuring = false;
    g_health.auto_result = false;
    /* 连续测量停在这里：保留最后一次读数，不把屏幕清成 --。
     * 下次点“开始”会走 UI_SetPage → Health_Reset()，自然从新的一轮开始。 */
    UI_SetMeasState(MEAS_DONE);
    Health_SaveLastVital();     /* 停止 = 保留读数并落 Flash */
    MAX30102_Shutdown();        /* 关掉 LED，省电 */
}

static void patch_xinlv(void)
{
    lv_obj_t *scr = guider_ui.xinlv;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (scr == s_xinlv_patched)
        return;

    /* 顶部左右对称：开始（蓝）/ 停止（浅灰），中心距屏幕中线 81px */
    meas_make_btn(scr, "开始", 12, 0x2195f6, 0xffffff, meas_start_cb);
    meas_make_btn(scr, "停止", 174, 0xe6e6e6, 0x333333, meas_stop_cb);
    /* "X 分钟前"：数值(45,234)上方、图片(到 206)下方的空隙 */
    s_hr_ago_lbl = meas_make_ago_lbl(scr, 45, 209, 150);
    s_xinlv_patched = scr;
}

static void patch_xueyang(void)
{
    lv_obj_t *scr = guider_ui.xueyang;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (scr == s_xueyang_patched)
        return;

    /* 与心率页完全相同的位置和配色 */
    meas_make_btn(scr, "开始", 12, 0x2195f6, 0xffffff, meas_start_cb);
    meas_make_btn(scr, "停止", 174, 0xe6e6e6, 0x333333, meas_stop_cb);
    /* "X 分钟前"：统一放在数值**上方**。血氧页布局是
     * 图标 img_2 到 191、数值从 215 开始，中间 24px 正好塞一行 18px 小字。 */
    s_spo2_ago_lbl = meas_make_ago_lbl(scr, 60, 192, 120);
    s_xueyang_patched = scr;
}

/* ---------- 睡眠页：开始/暂停计时 + 睡眠记录 ---------- */
static lv_obj_t *s_sleep_patched;
static bool      s_sleep_running;
static uint32_t  s_sleep_secs;        /* 本次会话累计秒数（只有点重置才归零） */
static uint32_t  s_sleep_base_secs;   /* 本次连续计时开始时的累计秒数 */
static TickType_t s_sleep_start_tick; /* 本次连续计时开始的 tick */
static uint32_t  s_sleep_pushed;      /* 已经写进记录里的秒数（暂停时只加新增部分） */
static bool      s_sleep_has_date;    /* 本次会话第一次开始计时时记下日期 */
static int       s_sleep_date_month;
static int       s_sleep_date_day;

#define SLEEP_REC_MAX 10
typedef struct {
    int      month;
    int      day;
    uint32_t secs;
} SleepRec;
static SleepRec s_sleep_recs[SLEEP_REC_MAX];
static int      s_sleep_rec_cnt;

/* 记录弹窗（挂在该屏幕上，随屏幕一起销毁） */
static lv_obj_t *s_sleep_pop;
static lv_obj_t *s_sleep_pop_list;                 /* 可上下滑动的记录列表 */
static lv_obj_t *s_sleep_pop_rows[SLEEP_REC_MAX];  /* 每条记录一行 */
static lv_obj_t *s_sleep_tab_btns[2];              /* 睡眠记录 / 深度睡眠 两个标签 */
static lv_obj_t *s_sleep_deep_lbl;                 /* 深度睡眠页占位 */
static int       s_sleep_tab;                      /* 0=睡眠记录，1=深度睡眠 */

static void sleep_push_record(void);   /* 离开/暂停时结算本次睡眠 */
static void sleep_pop_reset(void);     /* 记录弹窗随屏幕销毁后清指针 */
static void sleep_swap_buttons(bool running);
static void sleep_update_clock(void);
static uint32_t sleep_elapsed_secs(void);   /* 真实 tick 累计秒数（forget_screen 里先结算） */

/* ---------- 步数页：圆环只做显示，进度 = 当前步数 / 目标步数 ---------- */
static lv_obj_t *s_bushu_patched;
static int s_bushu_last_pct = -1;
static uint32_t s_bushu_last_steps = 0xFFFFFFFFu;

/* ---- 目标步数持久化 ----
 * 原来只是输入框里的临时文本：屏幕一重建就被 setup_scr_bushu 重置成 10000，重启更不用说。
 * 这里存 NVS，并在屏幕重建时回填。 */
#define STEP_GOAL_NVS_NS   "bushu"
#define STEP_GOAL_NVS_KEY  "goal"
#define STEP_GOAL_DEFAULT  10000
#define STEP_GOAL_MIN      100
#define STEP_GOAL_MAX      200000

static int s_step_goal = 0;   /* 已保存的目标步数；0 表示还没从 NVS 读过 */

static void step_goal_load(void)
{
    s_step_goal = STEP_GOAL_DEFAULT;

    nvs_handle_t h;
    uint32_t v = 0;
    if (nvs_open(STEP_GOAL_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u32(h, STEP_GOAL_NVS_KEY, &v) == ESP_OK &&
            v >= STEP_GOAL_MIN && v <= STEP_GOAL_MAX)
            s_step_goal = (int)v;
        nvs_close(h);
    }
}

static void step_goal_save(int goal)
{
    nvs_handle_t h;
    if (nvs_open(STEP_GOAL_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u32(h, STEP_GOAL_NVS_KEY, (uint32_t)goal);
        nvs_commit(h);
        nvs_close(h);
    }
}

static void bushu_update(void)
{
    /* 目标步数：优先用输入框，输入框空/非法时退回已保存的值 */
    int target = (s_step_goal > 0) ? s_step_goal : STEP_GOAL_DEFAULT;
    lv_obj_t *ta = guider_ui.bushu_ta_1;
    if (ta != NULL && lv_obj_is_valid(ta)) {
        int v = atoi(lv_textarea_get_text(ta));
        if (v > 0)
            target = v;

        /* 只在"输入结束"后落盘：输入框失焦（按了键盘确定或点到别处）且值真的变了。
         * 否则每敲一位都会写一次 flash。patch_bushu 每 200ms 跑一次，失焦后很快就能存下。 */
        if (v >= STEP_GOAL_MIN && v <= STEP_GOAL_MAX && v != s_step_goal &&
            !lv_obj_has_state(ta, LV_STATE_FOCUSED)) {
            s_step_goal = v;
            step_goal_save(v);
            ESP_LOGI("UI", "目标步数已保存：%d", v);
        }
    }

    uint32_t steps = Health_GetStepsToday();

    /* 大数字优先更新：不要因为圆环对象异常连步数也一起停住 */
    if (steps != s_bushu_last_steps &&
        guider_ui.bushu_spangroup_3 != NULL && lv_obj_is_valid(guider_ui.bushu_spangroup_3) &&
        guider_ui.bushu_spangroup_3_span != NULL) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%u", (unsigned)steps);
        lv_span_set_text(guider_ui.bushu_spangroup_3_span, buf);
        lv_spangroup_refr_mode(guider_ui.bushu_spangroup_3);
        s_bushu_last_steps = steps;
    }

    lv_obj_t *arc = guider_ui.bushu_arc_1;
    if (arc == NULL || !lv_obj_is_valid(arc))
        return;

    int pct = target > 0 ? (int)((uint64_t)steps * 100u / (uint32_t)target) : 0;
    if (pct > 100)
        pct = 100;
    if (pct < 0)
        pct = 0;

    if (pct != s_bushu_last_pct) {
        lv_arc_set_value(arc, pct);
        s_bushu_last_pct = pct;
    }
}

/* ---------- 记步页：每日步数历史 ---------- */
/* 菜单按钮照着睡眠页的 sleep_btn_1 做：透明按钮 + LV_SYMBOL_BARS，位置尺寸都一致。
 * 点开弹一个可上下滑动的列表：今天 + 最近 7 天，共 8 条。
 *
 * 字体是裁剪子集，这里只用了确定有字形的字：记录 / 关闭 / 月 日 步 + ASCII 数字。
 * （“数”和“今”在字库里没有，所以标题写“记录”，行内一律用日期，不写“今天”。） */
#define STEP_HIST_ROWS (STEPS_HISTORY_MAX)   /* 8 行：今天 1 + 历史 7 */

static lv_obj_t *s_step_pop;
static lv_obj_t *s_bushu_menu;

static void step_hist_close_cb(lv_event_t *e)
{
    (void)e;
    if (s_step_pop != NULL && lv_obj_is_valid(s_step_pop))
        lv_obj_del(s_step_pop);
    s_step_pop = NULL;
}

static void step_hist_open_cb(lv_event_t *e)
{
    (void)e;
    lv_obj_t *scr = guider_ui.bushu;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (s_step_pop != NULL && lv_obj_is_valid(s_step_pop))
        return;                              /* 已经开着，不叠加 */

    lv_obj_t *p = lv_obj_create(scr);
    s_step_pop = p;
    lv_obj_set_size(p, 208, 184);
    lv_obj_center(p);
    lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(p, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(p, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(p, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(p, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(p, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *title = lv_label_create(p);
    lv_label_set_text(title, "记录");
    lv_obj_set_style_text_font(title, &lv_font_zi18_sleep, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(title, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 6);

    /* 可上下滑动的列表 */
    lv_obj_t *list = lv_obj_create(p);
    lv_obj_set_size(list, 184, 116);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_set_style_bg_opa(list, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(list, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(list, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_row(list, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_layout(list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);

    char buf[64];
    int row = 0;

    /* 第 1 行是今天，往后是历史 */
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (lt != NULL && now > 0) {
        snprintf(buf, sizeof(buf), "%d月%d日   %lu步",
                 lt->tm_mon + 1, lt->tm_mday, (unsigned long)Health_GetStepsToday());
    } else {
        snprintf(buf, sizeof(buf), "%lu步", (unsigned long)Health_GetStepsToday());
    }

    StepsDayRecord hist[STEPS_HISTORY_MAX];
    int n = Health_GetStepsHistory(hist, STEPS_HISTORY_MAX);

    for (int i = -1; i < n && row < STEP_HIST_ROWS; i++) {
        if (i >= 0) {
            uint32_t d = hist[i].date;
            snprintf(buf, sizeof(buf), "%lu月%lu日   %lu步",
                     (unsigned long)((d / 100u) % 100u),
                     (unsigned long)(d % 100u),
                     (unsigned long)hist[i].steps);
        }
        lv_obj_t *l = lv_label_create(list);
        lv_label_set_text(l, buf);
        lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
        lv_obj_set_width(l, LV_PCT(100));
        lv_obj_set_style_text_font(l, &lv_font_zi18_sleep, LV_PART_MAIN | LV_STATE_DEFAULT);
        /* 今天用蓝色区分，历史用深灰 */
        lv_obj_set_style_text_color(l, lv_color_hex(i < 0 ? 0x2195f6 : 0x333333),
                                    LV_PART_MAIN | LV_STATE_DEFAULT);
        row++;
    }

    lv_obj_t *btn = lv_button_create(p);
    lv_obj_set_size(btn, 88, 26);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_set_style_radius(btn, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "关闭");
    lv_obj_set_style_text_font(bl, &lv_font_zi18_sleep, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(bl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(bl);
    lv_obj_add_event_cb(btn, step_hist_close_cb, LV_EVENT_CLICKED, NULL);
}

static void patch_bushu(void)
{
    lv_obj_t *scr = guider_ui.bushu;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (s_bushu_patched != NULL && !lv_obj_is_valid(s_bushu_patched))
        s_bushu_patched = NULL;

    if (scr != s_bushu_patched) {
        /* 屏幕重建后再兜底一次：圆环禁止点击拖动 */
        if (guider_ui.bushu_arc_1 != NULL && lv_obj_is_valid(guider_ui.bushu_arc_1))
            lv_obj_remove_flag(guider_ui.bushu_arc_1, LV_OBJ_FLAG_CLICKABLE);
        /* 设计里大数字居中在圆环下方；110 宽装不下 4 位数，这里略微加宽、保持居中且不换行 */
        lv_obj_t *sp = guider_ui.bushu_spangroup_3;
        if (sp != NULL && lv_obj_is_valid(sp)) {
            lv_obj_set_pos(sp, 54, 190);
            lv_obj_set_width(sp, 120);
            lv_spangroup_set_align(sp, LV_TEXT_ALIGN_CENTER);
            lv_spangroup_set_overflow(sp, LV_SPAN_OVERFLOW_CLIP);
            lv_spangroup_set_mode(sp, LV_SPAN_MODE_FIXED);
        }

        /* 右上角的菜单按钮：和睡眠页 sleep_btn_1 一模一样的样式与坐标，
         * 点开就是每日步数历史。大数字最右到 x=169，这里从 184 起不重叠。 */
        if (s_bushu_menu == NULL || !lv_obj_is_valid(s_bushu_menu)) {
            lv_obj_t *mb = lv_button_create(scr);
            s_bushu_menu = mb;
            lv_obj_set_pos(mb, 184, 211);
            lv_obj_set_size(mb, 38, 32);
            lv_obj_set_style_pad_all(mb, 0, LV_STATE_DEFAULT);
            lv_obj_set_style_bg_opa(mb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_border_width(mb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_shadow_width(mb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_radius(mb, 5, LV_PART_MAIN | LV_STATE_DEFAULT);
            /* 图标用黑色：记步页背景是浅色壁纸，原来照抄睡眠页的浅灰 0xc0c0c0 几乎看不见 */
            lv_obj_set_style_text_color(mb, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_t *lb = lv_label_create(mb);
            lv_label_set_text(lb, "" LV_SYMBOL_BARS " ");
            lv_obj_set_style_text_font(lb, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_text_color(lb, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_center(lb);
            lv_obj_add_event_cb(mb, step_hist_open_cb, LV_EVENT_CLICKED, NULL);
        }
        /* 把保存过的目标步数回填到输入框：setup_scr_bushu 每次重建都写死 "10000"，
         * 不回填的话用户改过的目标一离开页面就丢了。 */
        if (guider_ui.bushu_ta_1 != NULL && lv_obj_is_valid(guider_ui.bushu_ta_1)) {
            char gb[12];
            snprintf(gb, sizeof(gb), "%d",
                     (s_step_goal > 0) ? s_step_goal : STEP_GOAL_DEFAULT);
            lv_textarea_set_text(guider_ui.bushu_ta_1, gb);
        }

        s_bushu_last_pct = -1;
        s_bushu_last_steps = 0xFFFFFFFFu;
        s_bushu_patched = scr;
    }

    bushu_update();
}

static void patch_shezhi(void)
{
    lv_obj_t *scr = guider_ui.shezhi;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (s_shezhi_patched != NULL && !lv_obj_is_valid(s_shezhi_patched))
        s_shezhi_patched = NULL;
    if (scr == s_shezhi_patched)
        return;

    lv_obj_t *btns[5] = {
        guider_ui.shezhi_imgbtn_1,
        guider_ui.shezhi_imgbtn_2,
        guider_ui.shezhi_imgbtn_3,
        guider_ui.shezhi_imgbtn_4,
        guider_ui.shezhi_imgbtn_5,
    };
    for (uint32_t i = 0; i < 5; i++) {
        if (btns[i] == NULL || !lv_obj_is_valid(btns[i]))
            continue;
        /* 关掉 GUI Guider 自动的 CHECKABLE 切换，选中态由统一选中框表示 */
        lv_obj_remove_flag(btns[i], LV_OBJ_FLAG_CHECKABLE);
        lv_obj_add_event_cb(btns[i], shezhi_icon_cb, LV_EVENT_CLICKED, NULL);
    }

    shezhi_sel_create(scr);   /* 5 个图标共用一个 70x54 的蓝框 */
    s_shezhi_patched = scr;
}

/* 屏幕离开后会被 auto_del 释放；GUI Guider 生成的定时器/刷新代码仍拿旧指针，
 * 内存被新控件复用时会误改别的对象（例如主页时钟把弹窗按钮文字改成时间）。
 * 因此每离开一个屏幕就把该屏幕相关指针清空，下次进入时 setup_scr_* 会重新赋值。 */
static void forget_screen(lv_obj_t *scr)
{
    if (scr == NULL)
        return;

    if (scr == guider_ui.Home) {
        guider_ui.Home = NULL;
        guider_ui.Home_digital_clock_1 = NULL;
        guider_ui.Home_img_1 = NULL;
        guider_ui.Home_img_2 = NULL;
        guider_ui.Home_spangroup_1 = NULL;
        guider_ui.Home_spangroup_1_span = NULL;
        guider_ui.Home_spangroup_2 = NULL;
        guider_ui.Home_spangroup_3 = NULL;
        guider_ui.Home_spangroup_4 = NULL;
        guider_ui.Home_spangroup_5 = NULL;
        guider_ui.Home_spangroup_5_span = NULL;
        guider_ui.Home_spangroup_6 = NULL;
        guider_ui.Home_spangroup_6_span = NULL;
    } else if (scr == guider_ui.shezhi) {
        guider_ui.shezhi = NULL;
        guider_ui.shezhi_imgbtn_1 = NULL;
        guider_ui.shezhi_imgbtn_2 = NULL;
        guider_ui.shezhi_imgbtn_3 = NULL;
        guider_ui.shezhi_imgbtn_4 = NULL;
        guider_ui.shezhi_imgbtn_5 = NULL;
        s_sel_frame = NULL;   /* 选中框是屏幕子对象，随屏幕一起销毁 */
    } else if (scr == guider_ui.xinlv) {
        guider_ui.xinlv = NULL;
        guider_ui.xinlv_spangroup_2 = NULL;
        guider_ui.xinlv_spangroup_2_span = NULL;
        s_xinlv_patched = NULL;
    } else if (scr == guider_ui.xueyang) {
        guider_ui.xueyang = NULL;
        guider_ui.xueyang_spangroup_2 = NULL;
        guider_ui.xueyang_spangroup_2_span = NULL;
        s_xueyang_patched = NULL;
    } else if (scr == guider_ui.bushu) {
        guider_ui.bushu = NULL;
        guider_ui.bushu_ta_1 = NULL;
        guider_ui.bushu_arc_1 = NULL;
        guider_ui.bushu_spangroup_3 = NULL;
        guider_ui.bushu_spangroup_3_span = NULL;
        s_bushu_menu = NULL;   /* 菜单按钮和步数弹窗都是本屏子对象，随屏幕一起销毁 */
        s_step_pop   = NULL;
    } else if (scr == guider_ui.wifiledk) {
        guider_ui.wifiledk = NULL;
        s_auto_btn = NULL;   /* 自动检测按钮随屏幕销毁 */
        s_auto_lbl = NULL;
    } else if (scr == guider_ui.peizhi) {
        guider_ui.peizhi = NULL;
        if (s_pz_scan_t != NULL) { lv_timer_delete(s_pz_scan_t); s_pz_scan_t = NULL; }
        if (s_pz_conn_t != NULL) { lv_timer_delete(s_pz_conn_t); s_pz_conn_t = NULL; }
    } else if (scr == guider_ui.other) {
        guider_ui.other = NULL;
        guider_ui.other_ta_1 = NULL;
        guider_ui.other_ta_2 = NULL;
        guider_ui.other_img_1 = NULL;
        guider_ui.other_img_2 = NULL;
        guider_ui.other_img_3 = NULL;
    } else if (scr == guider_ui.sleep) {
        if (s_sleep_running) {
            /* 计时中离开页面：只把累计值结算到当前时刻并续上新的起点，
             * 不暂停、不写记录——只有手动“暂停”或“重置”才会停表 */
            s_sleep_secs = sleep_elapsed_secs();
            s_sleep_base_secs = s_sleep_secs;
            s_sleep_start_tick = xTaskGetTickCount();
        }
        guider_ui.sleep = NULL;
        guider_ui.sleep_animimg_1 = NULL;
        guider_ui.sleep_digital_clock_1 = NULL;
        guider_ui.sleep_spangroup_1 = NULL;
        guider_ui.sleep_spangroup_1_span = NULL;
        guider_ui.sleep_btn_1 = NULL;
        guider_ui.sleep_btn_1_label = NULL;
        guider_ui.sleep_btn_2 = NULL;
        guider_ui.sleep_btn_2_label = NULL;
        guider_ui.sleep_btn_3 = NULL;
        guider_ui.sleep_btn_3_label = NULL;
        sleep_pop_reset();
        s_sleep_patched = NULL;   /* 下次进入重新打补丁 */
    } else if (scr == guider_ui.zuozhe) {
        sed_save();   /* 离开页面时把剩余时间落盘，重新开机后接着倒计时，不归零 */
        guider_ui.zuozhe = NULL;
        s_sed_patched = NULL;
        s_sed_status_lbl = NULL;
        s_sed_btn = NULL;
        s_sed_btn_lbl = NULL;
        s_sed_ta = NULL;
    } else if (scr == guider_ui.OTAandother) {
        guider_ui.OTAandother = NULL;
        guider_ui.OTAandother_label_1 = NULL;
        guider_ui.OTAandother_imgbtn_2 = NULL;
        guider_ui.OTAandother_label_2 = NULL;
        guider_ui.OTAandother_imgbtn_3 = NULL;
        guider_ui.OTAandother_label_3 = NULL;
        guider_ui.OTAandother_imgbtn_4 = NULL;
        guider_ui.OTAandother_imgbtn_5 = NULL;   /* 天气图标/文字随屏幕一起销毁 */
        guider_ui.OTAandother_label_4 = NULL;
        s_ota_patched = NULL;
        s_ota_ver_lbl = NULL;
        s_ota_status_lbl = NULL;
        s_set_panel = NULL;
        /* 天气页是这块屏幕的子对象：屏幕销毁后指针必须清掉，
         * 否则下一次重建会拿到已经释放的地址（定时器每 500ms 会读它们） */
        s_wx_panel = NULL;
        s_wx_content = NULL;
        s_wx_hint = NULL;
        s_wx_hint_last[0] = '\0';
        Music_Stop();
        s_music_panel = NULL;
        s_music_status_lbl = NULL;
        s_music_song_btn[0] = NULL;
        s_music_song_btn[1] = NULL;
        s_music_song_lbl[0] = NULL;
        s_music_song_lbl[1] = NULL;
        s_music_play_lbl = NULL;
        if (s_music_timer != NULL) {
            lv_timer_delete(s_music_timer);
            s_music_timer = NULL;
        }
    }

    /* 记录用的指针也要清掉，避免新屏幕复用同一地址时被误判成“已打过补丁” */
    if (s_patched_scr == scr)
        s_patched_scr = NULL;
    if (s_shezhi_patched == scr)
        s_shezhi_patched = NULL;
    if (s_other_patched == scr)
        s_other_patched = NULL;
    if (s_bushu_patched == scr)
        s_bushu_patched = NULL;
    if (s_pz_patched == scr)
        s_pz_patched = NULL;
    if (s_home_patched == scr)
        s_home_patched = NULL;
    if (s_wifiledk_patched == scr)
        s_wifiledk_patched = NULL;
    if (s_safe_scr == scr)
        s_safe_scr = NULL;   /* 屏幕重建后要重新做安全区平移 */
}

/* 屏幕上的点击：点输入框就确保键盘弹出（✔ 收起后再点还能再弹），点别处就收起键盘 */
static void hide_kb_on_outside_click(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    /* 同一次点击：先由输入框弹出键盘，又冒泡到这里把键盘收掉 → 弹不出来。
     * 键盘刚弹出的这一瞬间忽略本事件。 */
    if (s_kb_show_ms != 0 && lv_tick_elaps(s_kb_show_ms) < 80)
        return;

    lv_obj_t *target = lv_event_get_target(e);
    if (target == NULL)
        return;

    /* 找到被点对象所属的输入框（点文字/光标也算点在输入框上） */
    lv_obj_t *hit_ta = NULL;
    for (lv_obj_t *p = target; p != NULL; p = lv_obj_get_parent(p)) {
        if (lv_obj_check_type(p, &lv_textarea_class)) {
            hit_ta = p;
            break;
        }
    }

    lv_obj_t *kb = sim_kb_get();

    if (hit_ta != NULL) {
        /* 显式重新弹键盘：只靠 FOCUSED 事件的话，✔ 关闭后再次点击不会再触发 */
        void *ud = lv_obj_get_user_data(hit_ta);
        int mode = ud != NULL ? (int)(intptr_t)ud : LV_KEYBOARD_MODE_NUMBER;
        if (mode < 0)
            mode = LV_KEYBOARD_MODE_NUMBER;

        lv_keyboard_set_mode(kb, (lv_keyboard_mode_t)mode);
        lv_obj_set_size(kb, 240, (mode == LV_KEYBOARD_MODE_NUMBER) ? 120 : 150);
        lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_keyboard_set_textarea(kb, hit_ta);
        lv_obj_remove_flag(kb, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    if (lv_obj_has_flag(kb, LV_OBJ_FLAG_HIDDEN))
        return;

    /* 点空白收起键盘时，也要把输入框里的值提交掉。
     * 原来只隐藏键盘、不发事件，导致“只有按 ✔ 才生效，点别处等于白输”。 */
    lv_obj_t *ta = lv_keyboard_get_textarea(kb);
    if (ta != NULL && lv_obj_is_valid(ta))
        lv_obj_send_event(ta, LV_EVENT_DEFOCUSED, NULL);

    lv_keyboard_set_textarea(kb, NULL);
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    if (ta != NULL && lv_obj_is_valid(ta))
        lv_obj_remove_state(ta, LV_STATE_FOCUSED);
}

/* ---------- 睡眠页实现：开始/暂停 + 秒表 + 记录弹窗 ---------- */
static void sleep_fmt_dur(char *buf, size_t sz, uint32_t secs)
{
    uint32_t h = secs / 3600u;
    uint32_t m = (secs / 60u) % 60u;
    uint32_t s = secs % 60u;
    if (h > 0)
        snprintf(buf, sz, "%u小时%02u分", (unsigned)h, (unsigned)m);
    else if (m > 0)
        snprintf(buf, sz, "%u分", (unsigned)m);
    else
        snprintf(buf, sz, "%u秒", (unsigned)s);
}

/* “深度睡眠”标签页的内容：把 sleep_stage 的统计填进去。
 *
 * 字体是 GUI Guider 按字符裁剪的子集（见 guider_fonts 目录下各 .c 的文件头 Opts 里的 --symbols 项），
 * 只有列出的字才有字形，所以这里刻意只用确定存在的字：
 *   深度睡眠 / 小 时 分 / 动 次 / 暂 无 记 录
 * 注意“翻身”“静止”这两个词的字库里没有，别写进去，否则会显示成空白。 */
static void sleep_deep_label_refresh(void)
{
    if (s_sleep_deep_lbl == NULL || !lv_obj_is_valid(s_sleep_deep_lbl))
        return;

    /* 字体/宽度/对齐在这里统一强制设置：不依赖创建处的样式，
     * 也避免多行文本在 LV_SIZE_CONTENT 下算错宽度、看起来像乱码。 */
    lv_obj_set_style_text_font(s_sleep_deep_lbl, &lv_font_zi18_sleep, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_width(s_sleep_deep_lbl, 180);
    lv_obj_set_style_text_align(s_sleep_deep_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);

    uint32_t deep  = SLEEPSTAGE_GetDeepSec();
    uint32_t turns = SLEEPSTAGE_GetTurnCount();

    if (deep == 0 && turns == 0 && !PWR_SleepModeActive()) {
        lv_label_set_text(s_sleep_deep_lbl, "暂无记录");
        return;
    }

    char dur[32];
    char buf[96];
    sleep_fmt_dur(dur, sizeof(dur), deep);
    snprintf(buf, sizeof(buf), "深度睡眠\n%s\n动 %u次", dur, (unsigned)turns);
    lv_label_set_text(s_sleep_deep_lbl, buf);
}

static void sleep_push_record(void)
{
    /* 暂停时只结算“还没记过”的那一段，避免重复累加 */
    if (!s_sleep_has_date)
        return;
    if (s_sleep_secs <= s_sleep_pushed)
        return;

    uint32_t delta = s_sleep_secs - s_sleep_pushed;
    int month = s_sleep_date_month;
    int day   = s_sleep_date_day;

    /* 同一天只保留一条记录，继续累加；换天后才新增一条 */
    if (s_sleep_rec_cnt > 0 &&
        s_sleep_recs[0].month == month && s_sleep_recs[0].day == day) {
        s_sleep_recs[0].secs += delta;
    } else {
        for (int i = SLEEP_REC_MAX - 1; i > 0; i--)
            s_sleep_recs[i] = s_sleep_recs[i - 1];
        s_sleep_recs[0].month = month;
        s_sleep_recs[0].day   = day;
        s_sleep_recs[0].secs  = delta;
        if (s_sleep_rec_cnt < SLEEP_REC_MAX)
            s_sleep_rec_cnt++;
    }

    s_sleep_pushed = s_sleep_secs;
}

/* 重置：秒表归零、结束本次会话；记录里的历史数据保留 */
static void sleep_reset_run(void)
{
    s_sleep_running = false;
    if (guider_ui.sleep_animimg_1 != NULL && lv_obj_is_valid(guider_ui.sleep_animimg_1))
        lv_anim_delete(guider_ui.sleep_animimg_1, NULL);

    s_sleep_secs = 0;
    s_sleep_base_secs = 0;
    s_sleep_start_tick = xTaskGetTickCount();
    s_sleep_pushed = 0;
    s_sleep_has_date = false;
    sleep_swap_buttons(false);
    sleep_update_clock();
}

static void sleep_pop_reset(void)
{
    s_sleep_pop = NULL;
    s_sleep_pop_list = NULL;
    s_sleep_tab_btns[0] = NULL;
    s_sleep_tab_btns[1] = NULL;
    s_sleep_deep_lbl = NULL;
    s_sleep_tab = 0;
    for (int i = 0; i < SLEEP_REC_MAX; i++)
        s_sleep_pop_rows[i] = NULL;
}

static void sleep_pop_refresh(void)
{
    char buf[64];
    char dur[32];

    if (s_sleep_pop_list == NULL || !lv_obj_is_valid(s_sleep_pop_list))
        return;

    /* 记录行：有记录就显示，没有就暂时全部隐藏 */
    for (int i = 0; i < SLEEP_REC_MAX; i++) {
        lv_obj_t *row = s_sleep_pop_rows[i];
        if (row == NULL || !lv_obj_is_valid(row))
            continue;

        if (i < s_sleep_rec_cnt) {
            sleep_fmt_dur(dur, sizeof(dur), s_sleep_recs[i].secs);
            snprintf(buf, sizeof(buf), "%d月%d日  %s", s_sleep_recs[i].month, s_sleep_recs[i].day, dur);
            lv_label_set_text(row, buf);
            lv_obj_remove_flag(row, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
        }
    }

    /* 列表回到顶部，避免上次滑动的位置留到这次 */
    lv_obj_scroll_to_y(s_sleep_pop_list, 0, LV_ANIM_OFF);
}

static void sleep_pop_close_cb(lv_event_t *e)
{
    (void)e;
    if (s_sleep_pop != NULL && lv_obj_is_valid(s_sleep_pop))
        lv_obj_add_flag(s_sleep_pop, LV_OBJ_FLAG_HIDDEN);
}

static void sleep_pop_apply_tab(void)
{
    bool rec = (s_sleep_tab == 0);

    if (s_sleep_pop_list != NULL && lv_obj_is_valid(s_sleep_pop_list)) {
        if (rec)
            lv_obj_remove_flag(s_sleep_pop_list, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_add_flag(s_sleep_pop_list, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_sleep_deep_lbl != NULL && lv_obj_is_valid(s_sleep_deep_lbl)) {
        if (rec)
            lv_obj_add_flag(s_sleep_deep_lbl, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_remove_flag(s_sleep_deep_lbl, LV_OBJ_FLAG_HIDDEN);
    }
    if (!rec)
        sleep_deep_label_refresh();   /* 切到“深度睡眠”时立刻按当前统计刷新一次 */

    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = s_sleep_tab_btns[i];
        if (b == NULL || !lv_obj_is_valid(b))
            continue;
        bool on = (i == s_sleep_tab);
        lv_obj_set_style_bg_color(b, lv_color_hex(on ? 0x2195f6 : 0xeaeaea),
                                  LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_t *l = lv_obj_get_child(b, 0);
        if (l != NULL)
            lv_obj_set_style_text_color(l, on ? lv_color_white() : lv_color_hex(0x555555),
                                        LV_PART_MAIN | LV_STATE_DEFAULT);
    }
}

/* 每秒刷一次“深度睡眠”标签页里的数字：弹窗没开或不在这一页时直接返回 */
static void sleep_deep_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_sleep_pop == NULL || !lv_obj_is_valid(s_sleep_pop))
        return;
    if (lv_obj_has_flag(s_sleep_pop, LV_OBJ_FLAG_HIDDEN))
        return;
    if (s_sleep_tab != 1)
        return;
    sleep_deep_label_refresh();
}

static void sleep_tab_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    s_sleep_tab = (int)(intptr_t)lv_event_get_user_data(e);
    sleep_pop_apply_tab();
}

static void sleep_pop_create(lv_obj_t *scr)
{
    if (s_sleep_pop != NULL && lv_obj_is_valid(s_sleep_pop))
        return;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;

    s_sleep_pop = lv_obj_create(scr);
    lv_obj_set_size(s_sleep_pop, 208, 210);
    lv_obj_align(s_sleep_pop, LV_ALIGN_CENTER, 0, -2);
    lv_obj_set_scrollbar_mode(s_sleep_pop, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(s_sleep_pop, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_sleep_pop, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_sleep_pop, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_sleep_pop, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_sleep_pop, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_sleep_pop, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_sleep_pop, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_sleep_pop, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_opa(s_sleep_pop, 80, LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 顶部两个标签：睡眠记录 / 深度睡眠 */
    const char *tab_txt[2] = { "睡眠记录", "深度睡眠" };
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = lv_button_create(s_sleep_pop);
        lv_obj_set_pos(b, 6 + i * 100, 6);
        lv_obj_set_size(b, 96, 28);
        lv_obj_set_style_radius(b, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(b, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, tab_txt[i]);
        lv_obj_set_style_text_font(l, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, sleep_tab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        s_sleep_tab_btns[i] = b;
    }

    /* 记录列表：固定高度、纵向可滑动，记录多了直接滑着看 */
    s_sleep_pop_list = lv_obj_create(s_sleep_pop);
    lv_obj_set_size(s_sleep_pop_list, 188, 126);
    lv_obj_align(s_sleep_pop_list, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_set_style_bg_opa(s_sleep_pop_list, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_sleep_pop_list, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_sleep_pop_list, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_row(s_sleep_pop_list, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scroll_dir(s_sleep_pop_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_sleep_pop_list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_layout(s_sleep_pop_list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_sleep_pop_list, LV_FLEX_FLOW_COLUMN);

    for (int i = 0; i < SLEEP_REC_MAX; i++) {
        s_sleep_pop_rows[i] = lv_label_create(s_sleep_pop_list);
        lv_label_set_text(s_sleep_pop_rows[i], "");
        lv_label_set_long_mode(s_sleep_pop_rows[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_width(s_sleep_pop_rows[i], LV_PCT(100));
        lv_obj_set_style_text_color(s_sleep_pop_rows[i], lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_font(s_sleep_pop_rows[i], &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    /* 深度睡眠页：先占位，后续用心率/MPU6050 判稳后填数据 */
    s_sleep_deep_lbl = lv_label_create(s_sleep_pop);
    lv_label_set_text(s_sleep_deep_lbl, "暂无记录");
    lv_obj_set_style_text_font(s_sleep_deep_lbl, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_sleep_deep_lbl, lv_color_hex(0x888888), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(s_sleep_deep_lbl, LV_ALIGN_TOP_MID, 0, 90);
    lv_obj_add_flag(s_sleep_deep_lbl, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *btn_close = lv_button_create(s_sleep_pop);
    lv_obj_set_size(btn_close, 92, 30);
    lv_obj_align(btn_close, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_set_style_bg_color(btn_close, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn_close, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn_close, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(btn_close, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn_close, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_t *close_lbl = lv_label_create(btn_close);
    lv_label_set_text(close_lbl, "关闭");
    lv_obj_set_style_text_color(close_lbl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(close_lbl, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(close_lbl);
    lv_obj_add_event_cb(btn_close, sleep_pop_close_cb, LV_EVENT_CLICKED, NULL);

    sleep_pop_apply_tab();
    lv_obj_add_flag(s_sleep_pop, LV_OBJ_FLAG_HIDDEN);
}

static void sleep_update_clock(void)
{
    lv_obj_t *lbl = guider_ui.sleep_digital_clock_1;
    if (lbl == NULL || !lv_obj_is_valid(lbl))
        return;
    uint32_t h = s_sleep_secs / 3600u;
    uint32_t m = (s_sleep_secs / 60u) % 60u;
    uint32_t s = s_sleep_secs % 60u;
    lv_label_set_text_fmt(lbl, "%u:%02u:%02u", (unsigned)h, (unsigned)m, (unsigned)s);
}

/* 按真实 tick 算已计时秒数：LVGL 1s 定时器会被渲染/SPI 卡顿推迟，
 * 原来每回调简单 +1 会让秒表越走越慢（定时器丢拍不补） */
static uint32_t sleep_elapsed_secs(void)
{
    if (!s_sleep_running)
        return s_sleep_secs;

    uint32_t ms = (uint32_t)(xTaskGetTickCount() - s_sleep_start_tick) * (uint32_t)portTICK_PERIOD_MS;
    return s_sleep_base_secs + ms / 1000u;
}

/* 今日睡眠总分钟数：给云端上报用。
 * 记录按日期倒序存放在 s_sleep_recs，第 0 条是今天才有；计时中还没写入记录的部分也计入。 */
/* 睡眠页秒表是否正在计时。
 * 低功耗模式会用它决定"要不要顺带统计深睡"：只有用户主动点了睡眠页的 ▶ 开始计时，
 * 才认为"他要睡了"，这时进低功耗才累计深睡；否则只是普通待机，不产生睡眠数据。 */
bool lv_ui_sleep_timer_running(void)
{
    return s_sleep_running;
}

uint32_t lv_ui_get_sleep_minutes_today(void)
{
    uint32_t secs = 0;

    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    int mon = lt ? lt->tm_mon + 1 : 0;
    int day = lt ? lt->tm_mday : 0;

    if (s_sleep_rec_cnt > 0 &&
        s_sleep_recs[0].month == mon && s_sleep_recs[0].day == day)
        secs = s_sleep_recs[0].secs;

    if (s_sleep_running) {
        uint32_t elapsed = sleep_elapsed_secs();
        if (elapsed > s_sleep_pushed)
            secs += elapsed - s_sleep_pushed;
    }

    return secs / 60u;
}

/* 由生成代码的每秒定时器调用（每进一次睡眠页会重置，跨页也会走到这里） */
void sim_sleep_tick(void)
{
    if (!s_sleep_running)
        return;
    if (guider_ui.sleep == NULL || !lv_obj_is_valid(guider_ui.sleep))
        return;
    s_sleep_secs = sleep_elapsed_secs();
    sleep_update_clock();
}

static void sleep_swap_buttons(bool running)
{
    lv_obj_t *play  = guider_ui.sleep_btn_2;
    lv_obj_t *pause = guider_ui.sleep_btn_3;
    if (play != NULL && lv_obj_is_valid(play)) {
        if (running)
            lv_obj_add_flag(play, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_remove_flag(play, LV_OBJ_FLAG_HIDDEN);
    }
    if (pause != NULL && lv_obj_is_valid(pause)) {
        if (running)
            lv_obj_remove_flag(pause, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_add_flag(pause, LV_OBJ_FLAG_HIDDEN);
    }
}

static void sleep_play_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    if (s_sleep_running)
        return;

    /* 暂停后继续计时：秒表不清零；只有“重置”才归零 */
    if (!s_sleep_has_date) {
        time_t now = time(NULL);
        struct tm *lt = localtime(&now);
        s_sleep_date_month = lt != NULL ? lt->tm_mon + 1 : 0;
        s_sleep_date_day   = lt != NULL ? lt->tm_mday : 0;
        s_sleep_has_date = true;
    }

    s_sleep_running = true;
    s_sleep_base_secs = s_sleep_secs;          /* 以当前累计值为新的起点 */
    s_sleep_start_tick = xTaskGetTickCount();  /* 之后按真实 tick 累加 */

    if (guider_ui.sleep_animimg_1 != NULL && lv_obj_is_valid(guider_ui.sleep_animimg_1))
        lv_animimg_start(guider_ui.sleep_animimg_1);

    sleep_swap_buttons(true);
    sleep_update_clock();
}

/* 重置图标：结束本次会话并把秒表清零（历史记录保留） */
static void sleep_reset_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    sleep_reset_run();
}

static void sleep_pause_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    if (!s_sleep_running)
        return;

    s_sleep_secs = sleep_elapsed_secs();   /* 先把真实经过时间结算进累计值 */
    s_sleep_running = false;

    if (guider_ui.sleep_animimg_1 != NULL && lv_obj_is_valid(guider_ui.sleep_animimg_1))
        lv_anim_delete(guider_ui.sleep_animimg_1, NULL);   /* 冻结当前帧 */

    sleep_push_record();
    sleep_swap_buttons(false);
    sleep_update_clock();
}

static void sleep_menu_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    sleep_pop_create(guider_ui.sleep);
    if (s_sleep_pop == NULL)
        return;
    sleep_pop_refresh();
    lv_obj_remove_flag(s_sleep_pop, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_sleep_pop);
}

static void patch_sleep(void)
{
    lv_obj_t *scr = guider_ui.sleep;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (s_sleep_patched != NULL && !lv_obj_is_valid(s_sleep_patched))
        s_sleep_patched = NULL;
    if (scr == s_sleep_patched)
        return;

    /* 设计字体（GUI Guider 24px）本身就带 ▶/⏸/☰ 字形，直接用，不再自建图标字体 */
    lv_obj_t *labels[3] = {
        guider_ui.sleep_btn_1_label,
        guider_ui.sleep_btn_2_label,
        guider_ui.sleep_btn_3_label,
    };
    for (int i = 0; i < 3; i++) {
        if (labels[i] != NULL && lv_obj_is_valid(labels[i]))
            lv_obj_set_style_text_font(labels[i], &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    /* 进入页面：计时中就一直走（离开页面不会暂停）；暂停后再进来也不会归零 */
    if (s_sleep_running) {
        s_sleep_secs = sleep_elapsed_secs();
        if (guider_ui.sleep_animimg_1 != NULL && lv_obj_is_valid(guider_ui.sleep_animimg_1))
            lv_animimg_start(guider_ui.sleep_animimg_1);
        sleep_swap_buttons(true);
    } else {
        if (guider_ui.sleep_animimg_1 != NULL && lv_obj_is_valid(guider_ui.sleep_animimg_1))
            lv_anim_delete(guider_ui.sleep_animimg_1, NULL);   /* 暂停态：冻结当前帧 */
        sleep_swap_buttons(false);
    }
    sleep_update_clock();
    sleep_pop_reset();

    /* 重置图标：与右侧 ☰ 关于 ▶ 对称（▶ 中心 123，☰ 中心 203，间距 80 → 重置中心 43） */
    lv_obj_t *reset_btn = lv_button_create(scr);
    lv_obj_set_pos(reset_btn, 26, 208);
    lv_obj_set_size(reset_btn, 34, 32);
    lv_obj_set_style_bg_opa(reset_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(reset_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(reset_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_t *reset_lbl = lv_label_create(reset_btn);
    lv_label_set_text(reset_lbl, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(reset_lbl, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(reset_lbl, lv_color_hex(0xc0c0c0), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(reset_lbl);
    lv_obj_add_event_cb(reset_btn, sleep_reset_cb, LV_EVENT_CLICKED, NULL);

    if (guider_ui.sleep_btn_2 != NULL && lv_obj_is_valid(guider_ui.sleep_btn_2))
        lv_obj_add_event_cb(guider_ui.sleep_btn_2, sleep_play_cb, LV_EVENT_CLICKED, NULL);
    if (guider_ui.sleep_btn_3 != NULL && lv_obj_is_valid(guider_ui.sleep_btn_3))
        lv_obj_add_event_cb(guider_ui.sleep_btn_3, sleep_pause_cb, LV_EVENT_CLICKED, NULL);
    if (guider_ui.sleep_btn_1 != NULL && lv_obj_is_valid(guider_ui.sleep_btn_1))
        lv_obj_add_event_cb(guider_ui.sleep_btn_1, sleep_menu_cb, LV_EVENT_CLICKED, NULL);

    s_sleep_patched = scr;
}

/* ---------- 久坐提醒：页面 UI + 倒计时 + 蜂鸣 ---------- */
/* 设计稿只给了标题/图片，这里在下方补：倒计时、自定义间隔输入、开始/暂停图标。
 * 开始/暂停和睡眠页一样用 ▶/⏸ 图标按键：暂停只是停表，不改剩余时间、也不显示“已暂停”；
 * 再按 ▶ 就从原来的剩余时间接着走（不再每次开启都把倒计时重置成整个间隔）。
 * 到点蜂鸣两声，之后自动开始下一轮；步数增加 20 步（起身走动）会重新计时。 */

static void sed_refresh_status(void);
static void sed_swap_buttons(bool running);

static void sed_save(void)
{
    nvs_handle_t h;
    if (nvs_open(SED_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "en", s_sed_running ? 1 : 0);
        nvs_set_i32(h, "min", (int32_t)s_sed_interval_min);
        nvs_set_i32(h, "rem", (int32_t)s_sed_remain_sec);   /* 剩余秒数，开机接着走 */
        nvs_set_i64(h, "ts", (int64_t)time(NULL));
        nvs_commit(h);
        nvs_close(h);
    }
}

static void sed_load(void)
{
    nvs_handle_t h;
    uint8_t en = 1;
    int32_t mn = 45;
    int32_t rem = 0;
    int64_t ts = 0;

    if (nvs_open(SED_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "en", &en);
        if (nvs_get_i32(h, "min", &mn) == ESP_OK && mn >= 5 && mn <= 180)
            s_sed_interval_min = (int)mn;
        nvs_get_i32(h, "rem", &rem);
        nvs_get_i64(h, "ts", &ts);
        nvs_close(h);
        s_sed_running = (en != 0);
    }

    int total = s_sed_interval_min * 60;
    if (rem > 0 && rem <= total) {
        /* 倒计时中：关机这段时间也要扣掉（按保存时刻到现在的实际秒数递减）；
         * 暂停中：时间冻结，开机后原样保留剩余时间 */
        int32_t used = 0;
        if (s_sed_running) {
            time_t now = time(NULL);
            if (ts > 1600000000LL && (int64_t)now > ts) {
                int64_t gap = (int64_t)now - ts;
                if (gap < 7LL * 24 * 3600)
                    used = (int32_t)gap;
            }
        }
        int32_t left = rem - used;
        s_sed_remain_sec = (left > 0) ? left : total;
    } else {
        s_sed_remain_sec = total;
    }
    s_sed_last_steps = Health_GetStepsToday();
}

/* 把当前间隔写回输入框（进入页面/提交/取消时用） */
static void sed_ta_show(void)
{
    if (s_sed_ta == NULL || !lv_obj_is_valid(s_sed_ta))
        return;
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", s_sed_interval_min);
    lv_textarea_set_text(s_sed_ta, buf);
}

/* 解析输入框里的分钟数：限幅 1~180，重置倒计时并保存
 * 下限必须允许 1 分钟：调试时想设 2 分钟验证提醒，原来钳到 5 分钟会“点了没反应” */
static void sed_apply_interval(void)
{
    if (s_sed_ta == NULL || !lv_obj_is_valid(s_sed_ta))
        return;
    int v = atoi(lv_textarea_get_text(s_sed_ta));
    if (v < 1)
        v = 1;
    if (v > 180)
        v = 180;

    s_sed_interval_min = v;
    s_sed_remain_sec = v * 60;
    s_sed_alarm_tick = 0;
    sed_save();
    sed_ta_show();
    sed_refresh_status();
}

/* 数字键盘 ✔/取消/点空白失焦时提交或还原 */
static void sed_ta_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);

    const int ta_home_y = 180;
    const int ta_edit_y = 124;   /* 键盘占住下半屏，输入时把输入框临时抬到图片下方 */

    if (code == LV_EVENT_FOCUSED) {
        if (s_sed_ta != NULL && lv_obj_is_valid(s_sed_ta))
            lv_obj_set_pos(s_sed_ta, 84, ta_edit_y);
        return;
    }

    if (code == LV_EVENT_READY || code == LV_EVENT_DEFOCUSED) {
        sed_apply_interval();
    } else if (code == LV_EVENT_CANCEL) {
        sed_ta_show();
    } else {
        return;
    }

    if (s_sed_ta != NULL && lv_obj_is_valid(s_sed_ta))
        lv_obj_set_pos(s_sed_ta, 84, ta_home_y);

    lv_obj_t *kb = sim_kb_get();
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    lv_keyboard_set_textarea(kb, NULL);
    if (s_sed_ta != NULL && lv_obj_is_valid(s_sed_ta))
        lv_obj_remove_state(s_sed_ta, LV_STATE_FOCUSED);
}

/* 图标按键：倒计时中显示 ⏸（点一下暂停），暂停时显示 ▶（点一下继续） */
static void sed_swap_buttons(bool running)
{
    if (s_sed_btn_lbl == NULL || !lv_obj_is_valid(s_sed_btn_lbl))
        return;
    lv_label_set_text(s_sed_btn_lbl, running ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

static void sed_refresh_status(void)
{
    if (s_sed_status_lbl == NULL || !lv_obj_is_valid(s_sed_status_lbl))
        return;

    if (s_sed_running && s_sed_alarm_tick != 0 && lv_tick_elaps(s_sed_alarm_tick) < 60000u) {
        lv_label_set_text(s_sed_status_lbl, "该起身活动了");
        lv_obj_set_style_text_color(s_sed_status_lbl, lv_color_hex(0xdc2626), LV_PART_MAIN | LV_STATE_DEFAULT);
        return;
    }

    char buf[32];
    snprintf(buf, sizeof(buf), "下次提醒 %d:%02d",
             s_sed_remain_sec / 60, s_sed_remain_sec % 60);
    lv_label_set_text(s_sed_status_lbl, buf);
    /* 暂停时只把时间调成灰色，不再出现“已暂停”三个字 */
    lv_obj_set_style_text_color(s_sed_status_lbl,
                                 lv_color_hex(s_sed_running ? 0x1f2937 : 0x94a3b8),
                                 LV_PART_MAIN | LV_STATE_DEFAULT);
}

/* 开始/暂停：暂停不清零，继续时从原剩余时间接着走 */
static void sed_toggle_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    s_sed_running = !s_sed_running;
    if (s_sed_running) {
        /* 暂停期间走的步数不算“起身”，从当前步数重新计 */
        s_sed_last_steps = Health_GetStepsToday();
    } else {
        s_sed_alarm_tick = 0;
    }
    sed_swap_buttons(s_sed_running);
    sed_save();
    sed_refresh_status();
    lv_ui_note_activity();
}

/* ---------------- 健康预警弹窗（心率/血氧/血压/体温/血糖超标） ----------------
 * 蜂鸣器在 sensor 任务里响三声并写好文案，这里 500ms 轮询取一次，有就弹窗。
 * 用 lv_layer_top()：盖在所有屏幕之上，切页也不会把它删掉。 */
static lv_obj_t *s_alert_pop = NULL;

static void alert_pop_delete(void)
{
    if (s_alert_pop != NULL && lv_obj_is_valid(s_alert_pop)) {
        lv_obj_delete(s_alert_pop);
    }
    s_alert_pop = NULL;
}

static void alert_close_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    alert_pop_delete();
}

static void alert_auto_close_cb(lv_timer_t *t)
{
    alert_pop_delete();
    lv_timer_delete(t);
}

static void alert_popup_show(const char *text)
{
    alert_pop_delete();                /* 有新的就替换旧的，不叠一堆 */

    s_alert_pop = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_alert_pop, 206, 158);
    lv_obj_center(s_alert_pop);
    lv_obj_set_scrollbar_mode(s_alert_pop, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(s_alert_pop, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_alert_pop, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_alert_pop, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_alert_pop, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_alert_pop, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_alert_pop, 16, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_opa(s_alert_pop, 90, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_alert_pop, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *title = lv_label_create(s_alert_pop);
    lv_label_set_text(title, "健康预警");
    lv_obj_set_pos(title, 13, 12);
    lv_obj_set_size(title, 180, 22);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(title, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(title, lv_color_hex(0xdc2626), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(title, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(title, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(title, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *body = lv_label_create(s_alert_pop);
    lv_label_set_text(body, text);
    lv_obj_set_pos(body, 13, 42);
    lv_obj_set_size(body, 180, 56);
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(body, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(body, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(body, lv_color_hex(0x111827), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(body, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(body, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(body, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *btn = lv_button_create(s_alert_pop);
    lv_obj_set_size(btn, 116, 34);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(btn, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(btn, alert_close_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "知道了");
    lv_obj_set_style_text_font(bl, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(bl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(bl);

    /* 10 秒自动关：万一用户没点，也别一直挡着屏幕 */
    lv_timer_create(alert_auto_close_cb, 10000, NULL);
}

/* ---------------- 跌倒报警弹窗 ----------------
 * 和阈值预警分开：红底、大字号、按钮写“我没事”，点了才停蜂鸣。
 * 没有 10 秒自动关——跌倒后用户可能动不了，弹窗留着比消失更安全。 */
static lv_obj_t *s_fall_pop = NULL;

static void fall_pop_delete(void)
{
    if (s_fall_pop != NULL && lv_obj_is_valid(s_fall_pop)) {
        lv_obj_delete(s_fall_pop);
    }
    s_fall_pop = NULL;
}

static void fall_close_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    Fall_Ack();            /* 停蜂鸣、清报警状态 */
    fall_pop_delete();
    lv_ui_note_activity();
}

static void fall_popup_show(const char *text)
{
    fall_pop_delete();                 /* 连续触发时只留一个 */

    s_fall_pop = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_fall_pop, 210, 180);
    lv_obj_center(s_fall_pop);
    lv_obj_set_scrollbar_mode(s_fall_pop, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(s_fall_pop, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_fall_pop, lv_color_hex(0xfff1f1), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_fall_pop, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_fall_pop, lv_color_hex(0xdc2626), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_fall_pop, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_fall_pop, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_fall_pop, 16, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_opa(s_fall_pop, 90, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_fall_pop, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *title = lv_label_create(s_fall_pop);
    lv_label_set_text(title, "跌倒报警");
    lv_obj_set_pos(title, 12, 12);
    lv_obj_set_size(title, 184, 30);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(title, &lv_font_zi24_fall, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(title, lv_color_hex(0xdc2626), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(title, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(title, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(title, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *body = lv_label_create(s_fall_pop);
    lv_label_set_text(body, text);
    lv_obj_set_pos(body, 12, 52);
    lv_obj_set_size(body, 184, 60);
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(body, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(body, &lv_font_zi24_fall, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(body, lv_color_hex(0x7f1d1d), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(body, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(body, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(body, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *btn = lv_button_create(s_fall_pop);
    lv_obj_set_size(btn, 124, 40);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xdc2626), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(btn, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(btn, fall_close_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "我没事");
    lv_obj_set_style_text_font(bl, &lv_font_zi24_fall, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(bl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(bl);

    lv_obj_move_foreground(s_fall_pop);
}

/* 500ms 轮询：有报警文案就弹窗；息屏时先亮屏 */
static void alert_poll_cb(lv_timer_t *t)
{
    (void)t;
    /* 跌倒报警优先处理：比阈值预警更紧急，单独弹窗 + 持续蜂鸣（蜂鸣由 fall_detect 自己循环） */
    char fbuf[24];
    if (Fall_TakeAlert(fbuf, sizeof(fbuf))) {
        if (s_screen_off) {
            lv_ui_toggle_display();
        }
        fall_popup_show(fbuf);
    }

    char buf[48];
    if (Buzzer_TakeAlertText(buf, sizeof(buf))) {
        if (s_screen_off) {
            lv_ui_toggle_display();
        }
        alert_popup_show(buf);
    }

    /* 两个弹窗都在 layer_top，谁后建谁在上面；跌倒弹窗要始终压在最前面 */
    if (s_fall_pop != NULL && lv_obj_is_valid(s_fall_pop)) {
        lv_obj_move_foreground(s_fall_pop);
    }
}

/* 久坐到点：大号 24px 文字 + 关闭按钮；关闭之前蜂鸣器一直“响一下停一下” */
static void sed_alarm_close_cb(lv_event_t *e)
{
    (void)e;
    s_sed_alarming = false;
    if (s_sed_beep_on) {
        s_sed_beep_on = false;
        Buzzer_Off();
    }
    if (s_sed_popup != NULL && lv_obj_is_valid(s_sed_popup))
        lv_obj_delete(s_sed_popup);
    s_sed_popup = NULL;
    lv_ui_note_activity();
}

static void sed_alarm_popup_create(void)
{
    if (s_sed_popup != NULL && lv_obj_is_valid(s_sed_popup))
        return;

    s_sed_popup = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_sed_popup, 204, 172);
    lv_obj_center(s_sed_popup);
    lv_obj_set_scrollbar_mode(s_sed_popup, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(s_sed_popup, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_sed_popup, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_sed_popup, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_sed_popup, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_sed_popup, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_sed_popup, 16, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_opa(s_sed_popup, 90, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_sed_popup, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *lbl = lv_label_create(s_sed_popup);
    lv_label_set_text(lbl, "该起身活动了");
    lv_obj_set_pos(lbl, 12, 24);
    lv_obj_set_size(lbl, 180, 64);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(lbl, &lv_font_zi24_alarm, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xdc2626), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *btn = lv_button_create(s_sed_popup);
    lv_obj_set_size(btn, 128, 44);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -16);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(btn, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(btn, sed_alarm_close_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "关闭");
    lv_obj_set_style_text_font(bl, &lv_font_zi24_alarm, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(bl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(bl);

    lv_obj_move_foreground(s_sed_popup);
}

/* 100ms 检查一次：响 250ms、停 750ms；弹窗关闭后停止 */
static void sed_alarm_beep_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_sed_alarming) {
        if (s_sed_beep_on) {
            s_sed_beep_on = false;
            Buzzer_Off();
        }
        return;
    }

    uint32_t now = lv_tick_get();
    uint32_t phase_ms = s_sed_beep_on ? 250u : 750u;
    if (now - s_sed_beep_last_ms >= phase_ms) {
        s_sed_beep_last_ms = now;
        s_sed_beep_on = !s_sed_beep_on;
        if (s_sed_beep_on)
            Buzzer_On();
        else
            Buzzer_Off();
    }
}

/* 重置图标：倒计时拉满整个间隔，但**不自动开始**，等用户点 ▶ 才计时（和睡眠页的 ⟳ 一致） */
static void sed_reset_cb(lv_event_t *e)
{
    (void)e;
    s_sed_remain_sec = s_sed_interval_min * 60;
    s_sed_alarm_tick = 0;
    s_sed_running = false;                       /* 停在暂停态 */
    s_sed_last_steps = Health_GetStepsToday();   /* 记下当前步数，避免刚重置就被判定为“已起身” */
    sed_swap_buttons(false);                     /* 显示 ▶ */
    sed_save();
    sed_refresh_status();
}

static void patch_zuozhe(void)
{
    lv_obj_t *scr = guider_ui.zuozhe;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (s_sed_patched != NULL && !lv_obj_is_valid(s_sed_patched))
        s_sed_patched = NULL;
    if (scr == s_sed_patched)
        return;

    /* 倒计时/提醒文字（18px） */
    s_sed_status_lbl = lv_label_create(scr);
    lv_obj_set_pos(s_sed_status_lbl, 20, 146);
    lv_obj_set_size(s_sed_status_lbl, 200, 26);
    lv_label_set_long_mode(s_sed_status_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_sed_status_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_sed_status_lbl, &lv_font_zi18_sed, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_sed_status_lbl, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_sed_status_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_sed_status_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_sed_status_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 间隔： [间隔] [ 45 ] [分钟]，整体居中；点数字弹数字键盘，可自行输入 1~180 */
    lv_obj_t *lab1 = lv_label_create(scr);
    lv_obj_set_pos(lab1, 38, 186);
    lv_obj_set_size(lab1, 40, 26);
    lv_label_set_text(lab1, "间隔");
    lv_obj_set_style_text_font(lab1, &lv_font_zi18_sed, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(lab1, lv_color_hex(0x475569), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(lab1, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(lab1, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    s_sed_ta = lv_textarea_create(scr);
    lv_obj_set_pos(s_sed_ta, 84, 180);
    lv_obj_set_size(s_sed_ta, 66, 34);
    lv_textarea_set_one_line(s_sed_ta, true);
    lv_textarea_set_max_length(s_sed_ta, 3);
    lv_textarea_set_accepted_chars(s_sed_ta, "0123456789");
    lv_obj_set_scroll_dir(s_sed_ta, LV_DIR_NONE);
    lv_obj_set_scrollbar_mode(s_sed_ta, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_color(s_sed_ta, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_sed_ta, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_sed_ta, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_sed_ta, lv_color_hex(0xdbe3ee), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_sed_ta, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_sed_ta, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(s_sed_ta, 5, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(s_sed_ta, 5, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(s_sed_ta, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(s_sed_ta, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_sed_ta, &lv_font_zi18_sed, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_sed_ta, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(s_sed_ta, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(s_sed_ta, sed_ta_event_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *lab2 = lv_label_create(scr);
    lv_obj_set_pos(lab2, 156, 186);
    lv_obj_set_size(lab2, 46, 26);
    lv_label_set_text(lab2, "分钟");
    lv_obj_set_style_text_font(lab2, &lv_font_zi18_sed, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(lab2, lv_color_hex(0x475569), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(lab2, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(lab2, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 开始/暂停：和睡眠页一样的透明图标按键，居中放在最下方 */
    s_sed_btn = lv_button_create(scr);
    lv_obj_set_pos(s_sed_btn, 99, 218);
    lv_obj_set_size(s_sed_btn, 42, 36);
    lv_obj_set_style_bg_opa(s_sed_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_sed_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_sed_btn, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_sed_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_sed_btn, lv_color_hex(0x64748b), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_sed_btn, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN | LV_STATE_DEFAULT);

    s_sed_btn_lbl = lv_label_create(s_sed_btn);
    lv_obj_set_width(s_sed_btn_lbl, LV_PCT(100));
    lv_obj_set_style_text_font(s_sed_btn_lbl, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_sed_btn_lbl, lv_color_hex(0x64748b), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(s_sed_btn_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_sed_btn_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(s_sed_btn_lbl, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_event_cb(s_sed_btn, sed_toggle_cb, LV_EVENT_CLICKED, NULL);

    /* 重置图标：与右侧开始/暂停对称（按钮中心 120，间距 80 → 重置中心 40） */
    lv_obj_t *reset_btn = lv_button_create(scr);
    lv_obj_set_pos(reset_btn, 23, 220);
    lv_obj_set_size(reset_btn, 34, 32);
    lv_obj_set_style_bg_opa(reset_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(reset_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(reset_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_t *reset_lbl = lv_label_create(reset_btn);
    lv_label_set_text(reset_lbl, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(reset_lbl, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(reset_lbl, lv_color_hex(0xc0c0c0), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(reset_lbl);
    lv_obj_add_event_cb(reset_btn, sed_reset_cb, LV_EVENT_CLICKED, NULL);

    s_sed_patched = scr;
    sed_swap_buttons(s_sed_running);
    sed_ta_show();
    sed_refresh_status();
}

/* 每秒检查：倒计时、步数起身重置、到点蜂鸣 */
static void sed_tick_cb(lv_timer_t *t)
{
    (void)t;
    uint32_t steps = Health_GetStepsToday();

    if (s_sed_running && steps >= s_sed_last_steps + 20u) {
        s_sed_remain_sec = s_sed_interval_min * 60;
        s_sed_alarm_tick = 0;
    }
    s_sed_last_steps = steps;

    if (s_sed_running && s_sed_remain_sec > 0) {
        s_sed_remain_sec--;
        if (s_sed_remain_sec == 0) {
            /* 到点：弹大号提示框，并持续“响一下停一下”，直到用户点“关闭” */
            s_sed_alarming = true;
            s_sed_beep_on = true;
            s_sed_beep_last_ms = lv_tick_get();
            Buzzer_On();
            s_sed_alarm_tick = lv_tick_get();
            sed_alarm_popup_create();
            if (s_screen_off)
                lv_ui_toggle_display();                 /* 息屏时先亮屏 */
            s_sed_remain_sec = s_sed_interval_min * 60; /* 自动开始下一轮 */
        }
    }
    sed_refresh_status();
}

/* ---------- 配置页：WiFi 扫描/连接（原生 esp_wifi + 5 槽位 NVS）+ 上传间隔 ---------- */
#define PZ_NET_MAX  20              /* 列表最多显示的 AP 数（与 iot_cloud 扫描上限一致） */

static lv_obj_t *s_pz_status;
static lv_obj_t *s_pz_hint;
static lv_obj_t *s_pz_list;
static lv_obj_t *s_pz_rows[PZ_NET_MAX];
static lv_obj_t *s_pz_pass;           /* 密码框 */
static lv_obj_t *s_pz_slot_btn;       /* 右上角槽位小按键（点一下切到下一个槽位） */
static lv_obj_t *s_pz_interval_lbl;   /* 上传间隔数值（只显示） */
static lv_obj_t *s_pz_interval_unit;  /* “秒”单位标签 */
static lv_obj_t *s_pz_interval_btn;   /* 盖在数值上的透明按钮 */
static lv_obj_t *s_pz_edit_ta;        /* 隐藏 textarea，只给键盘编辑用 */
static lv_obj_t *s_pz_pass_btn;       /* 密码框上的透明按钮 */
static bool      s_pz_kb_hooked;      /* 键盘 READY/CANCEL 只挂一次 */
static lv_obj_t *s_pz_kb_ta;          /* 键盘当前绑定的输入框（✔ 后用它清焦点） */
static int       s_pz_sel = -1;        /* 选中的扫描结果下标 */
static char      s_pz_ssid[33];        /* 选中/保存用的 SSID 文本 */
static int       s_upload_sec = 30;    /* 每多少秒上传一次 */

static void pz_close_kb(void);
static void pz_kb_show(lv_obj_t *ta, lv_keyboard_mode_t mode);   /* 定义在后面「键盘」那节 */

#define PZ_COLOR_BLUE 0x2195f6

static void pz_status_set(const char *txt)
{
    if (s_pz_status != NULL && lv_obj_is_valid(s_pz_status)) {
        /* 每次改文字都把颜色复位，免得失败的红字一直留着 */
        lv_obj_set_style_text_color(s_pz_status, lv_color_hex(0x1b5e93), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_label_set_text(s_pz_status, txt);
    }
}

/* 连接失败：文字变红，和“已连接”区分开 */
static void pz_status_fail(const char *txt)
{
    if (s_pz_status != NULL && lv_obj_is_valid(s_pz_status)) {
        lv_label_set_text(s_pz_status, txt);
        lv_obj_set_style_text_color(s_pz_status, lv_color_hex(0xd32f2f), LV_PART_MAIN | LV_STATE_DEFAULT);
    }
}

static void pz_select(int idx)
{
    s_pz_sel = idx;
    for (int i = 0; i < PZ_NET_MAX; i++) {
        lv_obj_t *row = s_pz_rows[i];
        if (row == NULL || !lv_obj_is_valid(row))
            continue;
        bool on = (i == idx);
        lv_obj_set_style_bg_opa(row, on ? 255 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_color(row, lv_color_hex(PZ_COLOR_BLUE), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_t *lbl = lv_obj_get_child(row, 0);
        if (lbl != NULL)
            lv_obj_set_style_text_color(lbl, on ? lv_color_white() : lv_color_hex(0x333333),
                                        LV_PART_MAIN | LV_STATE_DEFAULT);
    }
}

static void pz_row_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    pz_close_kb();
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    pz_select(idx);
    snprintf(s_pz_ssid, sizeof(s_pz_ssid), "%s", IOT_Wifi_ScanSSID(idx));
    /* 换了个 AP：把上一条“密码错误/失败”清掉，免得看着像这个也连不上 */
    if (IOT_Wifi_ConnectState() != IOT_WIFI_CONN_CONNECTING)
        pz_status_set(IOT_Wifi_IsConnected() ? "已连接" : "未连接");
}

/* 把 iot_cloud 的扫描结果回填到列表行 */
static void pz_show_networks(void)
{
    int n = IOT_Wifi_ScanCount();
    for (int i = 0; i < PZ_NET_MAX; i++) {
        lv_obj_t *row = s_pz_rows[i];
        if (row == NULL || !lv_obj_is_valid(row))
            continue;
        lv_obj_t *lbl = lv_obj_get_child(row, 0);
        if (i < n) {
            if (lbl != NULL)
                lv_label_set_text(lbl, IOT_Wifi_ScanSSID(i));
            lv_obj_remove_flag(row, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (s_pz_hint != NULL && lv_obj_is_valid(s_pz_hint)) {
        if (n == 0)
            lv_label_set_text(s_pz_hint, "未扫描");
        lv_obj_add_flag(s_pz_hint, LV_OBJ_FLAG_HIDDEN);
    }
    pz_status_set(n > 0 ? (IOT_Wifi_IsConnected() ? "已连接" : "未连接") : "无网络");
}

/* 扫描完成轮询：esp_wifi 扫描结果就绪后回填列表 */
static void pz_scan_poll_cb(lv_timer_t *t)
{
    if (IOT_Wifi_ScanDone()) {
        lv_timer_delete(t);
        s_pz_scan_t = NULL;
        if (s_pz_list != NULL && lv_obj_is_valid(s_pz_list))
            pz_show_networks();
    }
}

/* 连接结果轮询：看的是「这次手动连接」的结果，不是全局是否联网
 *（以前只看 IOT_Wifi_IsConnected，已连着 A 时去连 B，密码随便填也显示已连接） */
static void pz_conn_poll_cb(lv_timer_t *t)
{
    int st = IOT_Wifi_ConnectState();
    if (st == IOT_WIFI_CONN_CONNECTING)
        return;

    lv_timer_delete(t);
    s_pz_conn_t = NULL;

    if (s_pz_status == NULL || !lv_obj_is_valid(s_pz_status))
        return;

    if (st == IOT_WIFI_CONN_OK) {
        pz_status_set("已连接");
        return;
    }

    switch (IOT_Wifi_ConnectError()) {
    case IOT_WIFI_ERR_PASSWORD: pz_status_fail("密码错误"); break;
    case IOT_WIFI_ERR_NO_AP:    pz_status_fail("未找到网络"); break;
    case IOT_WIFI_ERR_TIMEOUT:  pz_status_fail("连接超时"); break;
    default:                    pz_status_fail("连接失败"); break;
    }
}

static void pz_scan_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    pz_close_kb();
    if (s_pz_list == NULL || !lv_obj_is_valid(s_pz_list))
        return;

    for (int i = 0; i < PZ_NET_MAX; i++)
        if (s_pz_rows[i] != NULL && lv_obj_is_valid(s_pz_rows[i]))
            lv_obj_add_flag(s_pz_rows[i], LV_OBJ_FLAG_HIDDEN);
    if (s_pz_hint != NULL && lv_obj_is_valid(s_pz_hint)) {
        lv_label_set_text(s_pz_hint, "扫描中");
        lv_obj_remove_flag(s_pz_hint, LV_OBJ_FLAG_HIDDEN);
    }
    pz_status_set("扫描中");
    s_pz_sel = -1;
    s_pz_ssid[0] = '\0';

    IOT_Wifi_ScanStart();                            /* 真机：发起 esp_wifi 扫描 */
    if (s_pz_scan_t != NULL)
        lv_timer_delete(s_pz_scan_t);
    s_pz_scan_t = lv_timer_create(pz_scan_poll_cb, 200, NULL);  /* 轮询扫描完成 */
}

static void pz_connect_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    pz_close_kb();
    if (s_pz_sel < 0 || s_pz_ssid[0] == '\0') {
        pz_status_set("无网络");   /* 字库子集里没有“请/先/选/择”，只能用现有字形 */
        return;
    }
    const char *pass = (s_pz_pass != NULL && lv_obj_is_valid(s_pz_pass)) ? lv_textarea_get_text(s_pz_pass) : "";
    pz_status_set("连接中");
    IOT_Wifi_Connect(s_pz_ssid, pass);               /* 真机：连接所选 AP */
    if (s_pz_conn_t != NULL)
        lv_timer_delete(s_pz_conn_t);
    s_pz_conn_t = lv_timer_create(pz_conn_poll_cb, 200, NULL);   /* 轮询连接结果 */
}

/* ---------- 槽位弹窗：列出 1~5 号槽位保存的 WiFi 名与密码 ---------- */
#define SLOT_POP_W  214
#define SLOT_POP_H  212
#define SLOT_ROW_H  36

static lv_obj_t *s_slot_pop;                                  /* 半透明遮罩（挂在顶层） */
static lv_obj_t *s_slot_pop_rows[IOT_WIFI_SLOT_MAX];
static lv_obj_t *s_slot_pop_names[IOT_WIFI_SLOT_MAX];
static lv_obj_t *s_slot_list_panel;                           /* 一级：槽位列表 */
static lv_obj_t *s_slot_det_panel;                            /* 二级：单个槽位的账号/密码 */
static lv_obj_t *s_slot_det_title;
static lv_obj_t *s_slot_det_ssid;
static lv_obj_t *s_slot_det_pwd;
static int       s_slot_det_idx = 1;

/* 三级：改某个槽位的密码（小卡片贴顶部，下半屏留给键盘） */
static lv_obj_t *s_slot_edit_panel;
static lv_obj_t *s_slot_edit_ssid;
static lv_obj_t *s_slot_edit_ta;
static int       s_slot_edit_idx = 1;

static void slot_use_and_connect(int slot, const char *pass_override);

static void slot_pop_highlight(void)
{
    for (int i = 0; i < IOT_WIFI_SLOT_MAX; i++) {
        lv_obj_t *row = s_slot_pop_rows[i];
        if (row == NULL || !lv_obj_is_valid(row))
            continue;
        bool on = ((i + 1) == s_wifi_slot);
        lv_obj_set_style_bg_opa(row, on ? 255 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_color(row, lv_color_hex(PZ_COLOR_BLUE), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(s_slot_pop_names[i], on ? lv_color_white() : lv_color_hex(0x222222),
                                    LV_PART_MAIN | LV_STATE_DEFAULT);
    }
}

static void slot_pop_close(void)
{
    hide_kb_now();      /* 弹窗关掉时别把键盘留在屏幕上 */
    if (s_slot_pop != NULL && lv_obj_is_valid(s_slot_pop))
        lv_obj_add_flag(s_slot_pop, LV_OBJ_FLAG_HIDDEN);
}

/* 选中某个槽位：更新右上角小按键上的数字，并关掉弹窗（slot=0 表示只是点空白关闭） */
static void slot_pick(int slot)
{
    if (slot < 1 || slot > IOT_WIFI_SLOT_MAX) {
        slot_pop_close();
        return;
    }

    s_wifi_slot = slot;
    lv_obj_t *lbl = (s_pz_slot_btn != NULL && lv_obj_is_valid(s_pz_slot_btn)) ? lv_obj_get_child(s_pz_slot_btn, 0) : NULL;
    if (lbl != NULL) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", s_wifi_slot);
        lv_label_set_text(lbl, buf);
    }
    slot_pop_close();
}

/* 二级：点开某个槽位，显示这个槽位存的账号（WiFi 名）和密码 */
static void slot_detail_open(int slot)
{
    char ssid[33];
    char pass[64];
    if (!IOT_Wifi_LoadSlot(slot, ssid, sizeof(ssid), pass, sizeof(pass))) {
        ssid[0] = '\0';
        pass[0] = '\0';
    }

    s_slot_det_idx = slot;
    lv_label_set_text_fmt(s_slot_det_title, "槽位 %d", slot);
    lv_label_set_text(s_slot_det_ssid, ssid[0] != '\0' ? ssid : "空");
    lv_label_set_text(s_slot_det_pwd, pass[0] != '\0' ? pass : "空");

    if (s_slot_list_panel != NULL && lv_obj_is_valid(s_slot_list_panel))
        lv_obj_add_flag(s_slot_list_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_slot_det_panel != NULL && lv_obj_is_valid(s_slot_det_panel))
        lv_obj_remove_flag(s_slot_det_panel, LV_OBJ_FLAG_HIDDEN);
}

/* 用某个槽位的账号/密码立刻连接：“选用”和“保存并连接”都走这里。
 * pass_override != NULL 表示刚改过密码：写回该槽位，再用新密码连。 */
static void slot_use_and_connect(int slot, const char *pass_override)
{
    char ssid[33] = { 0 };
    char pass[64] = { 0 };

    if (slot < 1 || slot > IOT_WIFI_SLOT_MAX)
        return;
    if (!IOT_Wifi_LoadSlot(slot, ssid, sizeof(ssid), pass, sizeof(pass)) || ssid[0] == '\0') {
        slot_pop_close();       /* 空槽位：直接关掉，没什么可连的 */
        return;
    }

    if (pass_override != NULL) {
        snprintf(pass, sizeof(pass), "%s", pass_override);
        IOT_Wifi_SaveSlot(slot, ssid, pass);   /* 改过的密码写回 NVS */
    }

    hide_kb_now();
    slot_pick(slot);            /* 设为当前槽位 + 关弹窗 */

    if (s_pz_status == NULL || !lv_obj_is_valid(s_pz_status))
        return;

    /* 回到配置页显示进度，结果还是由 pz_conn_poll_cb 统一刷新 */
    pz_status_set("连接中");
    IOT_Wifi_Connect(ssid, pass);
    if (s_pz_conn_t != NULL) {
        lv_timer_delete(s_pz_conn_t);
        s_pz_conn_t = NULL;
    }
    s_pz_conn_t = lv_timer_create(pz_conn_poll_cb, 200, NULL);
}

/* 详情页“选用”：用这个槽位已保存的密码连接 */
static void slot_detail_use_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    slot_use_and_connect(s_slot_det_idx, NULL);
}

/* 详情页“修改”：打开改密码小卡片（贴顶部，键盘在下半屏） */
static void slot_edit_open(void)
{
    char ssid[33] = { 0 };
    char pass[64] = { 0 };

    if (!IOT_Wifi_LoadSlot(s_slot_det_idx, ssid, sizeof(ssid), pass, sizeof(pass))) {
        ssid[0] = '\0';
        pass[0] = '\0';
    }

    s_slot_edit_idx = s_slot_det_idx;
    lv_label_set_text(s_slot_edit_ssid, ssid[0] != '\0' ? ssid : "空");
    lv_textarea_set_text(s_slot_edit_ta, pass);

    if (s_slot_det_panel != NULL && lv_obj_is_valid(s_slot_det_panel))
        lv_obj_add_flag(s_slot_det_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_slot_edit_panel != NULL && lv_obj_is_valid(s_slot_edit_panel)) {
        lv_obj_remove_flag(s_slot_edit_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_slot_edit_panel);
    }

    pz_kb_show(s_slot_edit_ta, LV_KEYBOARD_MODE_TEXT_LOWER);
}

static void slot_detail_edit_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    slot_edit_open();
}

/* 点输入框重新弹键盘（键盘被 ✘ 收起后再点一下就能继续改） */
static void slot_edit_ta_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    pz_kb_show(s_slot_edit_ta, LV_KEYBOARD_MODE_TEXT_LOWER);
}

static void slot_edit_cancel_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    hide_kb_now();
    if (s_slot_edit_panel != NULL && lv_obj_is_valid(s_slot_edit_panel))
        lv_obj_add_flag(s_slot_edit_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_slot_det_panel != NULL && lv_obj_is_valid(s_slot_det_panel))
        lv_obj_remove_flag(s_slot_det_panel, LV_OBJ_FLAG_HIDDEN);
}

/* “保存并连接”：把输入框里的密码写回槽位并立刻用它连接 */
static void slot_edit_save_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    slot_use_and_connect(s_slot_edit_idx, lv_textarea_get_text(s_slot_edit_ta));
}

/* 详情页“返回”：回到槽位列表 */
static void slot_detail_back_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    if (s_slot_det_panel != NULL && lv_obj_is_valid(s_slot_det_panel))
        lv_obj_add_flag(s_slot_det_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_slot_list_panel != NULL && lv_obj_is_valid(s_slot_list_panel))
        lv_obj_remove_flag(s_slot_list_panel, LV_OBJ_FLAG_HIDDEN);
}

static void slot_row_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    if (slot < 1 || slot > IOT_WIFI_SLOT_MAX) {
        slot_pop_close();
        return;
    }
    slot_detail_open(slot);
}

static void slot_pop_create(void)
{
    s_slot_list_panel = NULL;
    s_slot_det_panel = NULL;
    s_slot_det_title = NULL;
    s_slot_det_ssid = NULL;
    s_slot_det_pwd = NULL;
    s_slot_edit_panel = NULL;
    s_slot_edit_ssid = NULL;
    s_slot_edit_ta = NULL;

    s_slot_pop = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_slot_pop, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_slot_pop, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_slot_pop, 110, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_slot_pop, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_slot_pop, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_slot_pop, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_flag(s_slot_pop, LV_OBJ_FLAG_HIDDEN);

    s_slot_list_panel = lv_obj_create(s_slot_pop);
    lv_obj_set_size(s_slot_list_panel, SLOT_POP_W, SLOT_POP_H);
    lv_obj_center(s_slot_list_panel);
    lv_obj_set_style_bg_color(s_slot_list_panel, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_slot_list_panel, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_slot_list_panel, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_slot_list_panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_slot_list_panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scroll_dir(s_slot_list_panel, LV_DIR_NONE);
    lv_obj_set_scrollbar_mode(s_slot_list_panel, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *title = lv_label_create(s_slot_list_panel);
    lv_label_set_text(title, "WiFi 槽位");
    lv_obj_set_style_text_font(title, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(title, lv_color_hex(0x1b5e93), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 4);

    /* 点击遮罩空白处关闭 */
    lv_obj_add_event_cb(s_slot_pop, slot_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)0);

    for (int i = 0; i < IOT_WIFI_SLOT_MAX; i++) {
        lv_obj_t *row = lv_button_create(s_slot_list_panel);
        lv_obj_set_pos(row, 6, 28 + i * SLOT_ROW_H);
        lv_obj_set_size(row, SLOT_POP_W - 12, SLOT_ROW_H - 4);
        lv_obj_set_style_bg_opa(row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_radius(row, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_add_event_cb(row, slot_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(i + 1));

        lv_obj_t *name = lv_label_create(row);
        lv_label_set_text(name, "-");
        lv_obj_set_width(name, SLOT_POP_W - 46);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(name, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(name, lv_color_hex(0x222222), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 6, 0);

        /* 右侧 “>” 提示这一行还能点开看详情 */
        lv_obj_t *arrow = lv_label_create(row);
        lv_label_set_text(arrow, ">");
        lv_obj_set_style_text_font(arrow, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(arrow, lv_color_hex(0x999999), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -8, 0);

        s_slot_pop_rows[i] = row;
        s_slot_pop_names[i] = name;
    }

    /* ---------- 第二级：点开某个槽位，看这个槽位的账号 + 密码 ---------- */
    s_slot_det_panel = lv_obj_create(s_slot_pop);
    lv_obj_set_size(s_slot_det_panel, 220, 244);
    lv_obj_center(s_slot_det_panel);
    lv_obj_set_style_bg_color(s_slot_det_panel, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_slot_det_panel, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_slot_det_panel, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_slot_det_panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_slot_det_panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scroll_dir(s_slot_det_panel, LV_DIR_NONE);
    lv_obj_set_scrollbar_mode(s_slot_det_panel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(s_slot_det_panel, LV_OBJ_FLAG_HIDDEN);

    s_slot_det_title = lv_label_create(s_slot_det_panel);
    lv_label_set_text(s_slot_det_title, "槽位 1");
    lv_obj_set_style_text_font(s_slot_det_title, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_slot_det_title, lv_color_hex(0x1b5e93), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(s_slot_det_title, LV_ALIGN_TOP_MID, 0, 4);

    lv_obj_t *acc_lbl = lv_label_create(s_slot_det_panel);
    lv_label_set_text(acc_lbl, "账号");
    lv_obj_set_style_text_font(acc_lbl, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(acc_lbl, lv_color_hex(0x8a8a8a), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_pos(acc_lbl, 14, 32);

    s_slot_det_ssid = lv_label_create(s_slot_det_panel);
    lv_label_set_text(s_slot_det_ssid, "空");
    lv_obj_set_pos(s_slot_det_ssid, 14, 52);
    lv_obj_set_size(s_slot_det_ssid, 192, 54);
    lv_label_set_long_mode(s_slot_det_ssid, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_slot_det_ssid, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_slot_det_ssid, lv_color_hex(0x222222), LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *pwd_lbl = lv_label_create(s_slot_det_panel);
    lv_label_set_text(pwd_lbl, "密码");
    lv_obj_set_style_text_font(pwd_lbl, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(pwd_lbl, lv_color_hex(0x8a8a8a), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_pos(pwd_lbl, 14, 108);

    s_slot_det_pwd = lv_label_create(s_slot_det_panel);
    lv_label_set_text(s_slot_det_pwd, "空");
    lv_obj_set_pos(s_slot_det_pwd, 14, 128);
    lv_obj_set_size(s_slot_det_pwd, 192, 56);
    lv_label_set_long_mode(s_slot_det_pwd, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_slot_det_pwd, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_slot_det_pwd, lv_color_hex(0x222222), LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 三个按钮：修改 / 选用 / 返回（220 宽：8+64、78+64、148+64） */
    lv_obj_t *edit_btn = lv_button_create(s_slot_det_panel);
    lv_obj_set_pos(edit_btn, 8, 200);
    lv_obj_set_size(edit_btn, 64, 32);
    lv_obj_set_style_bg_color(edit_btn, lv_color_hex(0xe6e6e6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(edit_btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(edit_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(edit_btn, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(edit_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(edit_btn, slot_detail_edit_cb, LV_EVENT_CLICKED, NULL);
    {
        lv_obj_t *t = lv_label_create(edit_btn);
        lv_label_set_text(t, "修改");
        lv_obj_set_style_text_font(t, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(t, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(t);
    }

    lv_obj_t *use_btn = lv_button_create(s_slot_det_panel);
    lv_obj_set_pos(use_btn, 78, 200);
    lv_obj_set_size(use_btn, 64, 32);
    lv_obj_set_style_bg_color(use_btn, lv_color_hex(PZ_COLOR_BLUE), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(use_btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(use_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(use_btn, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(use_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(use_btn, slot_detail_use_cb, LV_EVENT_CLICKED, NULL);
    {
        lv_obj_t *t = lv_label_create(use_btn);
        lv_label_set_text(t, "选用");
        lv_obj_set_style_text_font(t, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(t, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(t);
    }

    lv_obj_t *back_btn = lv_button_create(s_slot_det_panel);
    lv_obj_set_pos(back_btn, 148, 200);
    lv_obj_set_size(back_btn, 64, 32);
    lv_obj_set_style_bg_color(back_btn, lv_color_hex(0xe6e6e6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(back_btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(back_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(back_btn, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(back_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(back_btn, slot_detail_back_cb, LV_EVENT_CLICKED, NULL);
    {
        lv_obj_t *t = lv_label_create(back_btn);
        lv_label_set_text(t, "返回");
        lv_obj_set_style_text_font(t, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(t, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(t);
    }

    /* ---------- 第三级：改密码小卡片 ----------
     * 只占屏幕上半部分（4~128），下半屏 130~280 留给键盘，输入时不会被挡住 */
    s_slot_edit_panel = lv_obj_create(s_slot_pop);
    lv_obj_set_size(s_slot_edit_panel, 228, 124);
    lv_obj_align(s_slot_edit_panel, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_bg_color(s_slot_edit_panel, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_slot_edit_panel, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_slot_edit_panel, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_slot_edit_panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_slot_edit_panel, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scroll_dir(s_slot_edit_panel, LV_DIR_NONE);
    lv_obj_set_scrollbar_mode(s_slot_edit_panel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(s_slot_edit_panel, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *etitle = lv_label_create(s_slot_edit_panel);
    lv_label_set_text(etitle, "修改密码");
    lv_obj_set_style_text_font(etitle, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(etitle, lv_color_hex(0x1b5e93), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(etitle, LV_ALIGN_TOP_MID, 0, 3);

    s_slot_edit_ssid = lv_label_create(s_slot_edit_panel);
    lv_label_set_text(s_slot_edit_ssid, "-");
    lv_obj_set_pos(s_slot_edit_ssid, 12, 23);
    lv_obj_set_size(s_slot_edit_ssid, 204, 18);
    lv_label_set_long_mode(s_slot_edit_ssid, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_slot_edit_ssid, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_slot_edit_ssid, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_slot_edit_ssid, lv_color_hex(0x666666), LV_PART_MAIN | LV_STATE_DEFAULT);

    s_slot_edit_ta = lv_textarea_create(s_slot_edit_panel);
    lv_obj_set_pos(s_slot_edit_ta, 12, 44);
    lv_obj_set_size(s_slot_edit_ta, 204, 34);
    lv_textarea_set_one_line(s_slot_edit_ta, true);
    lv_textarea_set_max_length(s_slot_edit_ta, 63);
    lv_textarea_set_placeholder_text(s_slot_edit_ta, "password");
    lv_obj_set_style_text_font(s_slot_edit_ta, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_slot_edit_ta, lv_color_hex(0x222222), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_slot_edit_ta, lv_color_hex(0xf7f9fc), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_slot_edit_ta, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_slot_edit_ta, lv_color_hex(0xdbe3ee), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_slot_edit_ta, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_slot_edit_ta, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_slot_edit_ta, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(s_slot_edit_ta, slot_edit_ta_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *save_btn = lv_button_create(s_slot_edit_panel);
    lv_obj_set_pos(save_btn, 10, 86);
    lv_obj_set_size(save_btn, 128, 28);
    lv_obj_set_style_bg_color(save_btn, lv_color_hex(PZ_COLOR_BLUE), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(save_btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(save_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(save_btn, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(save_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(save_btn, slot_edit_save_cb, LV_EVENT_CLICKED, NULL);
    {
        lv_obj_t *t = lv_label_create(save_btn);
        lv_label_set_text(t, "保存并连接");
        lv_obj_set_style_text_font(t, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(t, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(t);
    }

    lv_obj_t *cancel_btn = lv_button_create(s_slot_edit_panel);
    lv_obj_set_pos(cancel_btn, 144, 86);
    lv_obj_set_size(cancel_btn, 74, 28);
    lv_obj_set_style_bg_color(cancel_btn, lv_color_hex(0xe6e6e6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(cancel_btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(cancel_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(cancel_btn, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(cancel_btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(cancel_btn, slot_edit_cancel_cb, LV_EVENT_CLICKED, NULL);
    {
        lv_obj_t *t = lv_label_create(cancel_btn);
        lv_label_set_text(t, "取消");
        lv_obj_set_style_text_font(t, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(t, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(t);
    }
}

/* 打开弹窗：每次打开都从 NVS 重新读 5 个槽位的 SSID/密码 */
static void slot_pop_open(void)
{
    if (s_slot_pop == NULL || !lv_obj_is_valid(s_slot_pop)) {
        s_slot_pop = NULL;
        slot_pop_create();
    }

    char ssid[33];
    char pass[64];
    for (int i = 0; i < IOT_WIFI_SLOT_MAX; i++) {
        bool ok = IOT_Wifi_LoadSlot(i + 1, ssid, sizeof(ssid), pass, sizeof(pass));
        if (ok && ssid[0] != '\0')
            lv_label_set_text_fmt(s_slot_pop_names[i], "%d  %s", i + 1, ssid);
        else
            lv_label_set_text_fmt(s_slot_pop_names[i], "%d  空", i + 1);
    }
    slot_pop_highlight();

    /* 每次打开都从一级列表开始 */
    hide_kb_now();
    if (s_slot_edit_panel != NULL && lv_obj_is_valid(s_slot_edit_panel))
        lv_obj_add_flag(s_slot_edit_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_slot_det_panel != NULL && lv_obj_is_valid(s_slot_det_panel))
        lv_obj_add_flag(s_slot_det_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_slot_list_panel != NULL && lv_obj_is_valid(s_slot_list_panel))
        lv_obj_remove_flag(s_slot_list_panel, LV_OBJ_FLAG_HIDDEN);

    lv_obj_remove_flag(s_slot_pop, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_slot_pop);
}

/* 右上角槽位小按键：点开弹窗，列出 5 个槽位已保存的 WiFi 名和密码 */
static void pz_slot_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    pz_close_kb();
    slot_pop_open();
}

static void pz_save_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    pz_close_kb();
    if (s_pz_sel < 0 || s_pz_ssid[0] == '\0') {
        pz_status_set("无网络");
        return;
    }
    const char *pass = (s_pz_pass != NULL && lv_obj_is_valid(s_pz_pass)) ? lv_textarea_get_text(s_pz_pass) : "";
    IOT_Wifi_SaveSlot(s_wifi_slot, s_pz_ssid, pass);  /* 真机：写入当前槽位 NVS */
    pz_status_set("已保存");
}

/* 上传间隔：数字键盘输入（和步数目标输入框同样的交互） */
/* 把 s_upload_sec 显示到间隔标签上 */
static void pz_interval_show(void)
{
    char buf[16];
    if (s_pz_interval_lbl == NULL || !lv_obj_is_valid(s_pz_interval_lbl))
        return;
    snprintf(buf, sizeof(buf), "%d", s_upload_sec);
    lv_label_set_text(s_pz_interval_lbl, buf);
}

/* 键盘输入时实时预览到间隔标签（没点 ✔ 也能看到正在输入的数字） */
static void pz_edit_ta_changed_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED)
        return;
    if (s_pz_interval_lbl == NULL || !lv_obj_is_valid(s_pz_interval_lbl))
        return;
    const char *txt = lv_textarea_get_text(s_pz_edit_ta);
    lv_label_set_text(s_pz_interval_lbl, txt != NULL ? txt : "");
}

static void pz_close_kb(void)
{
    hide_kb_now();
    s_pz_kb_ta = NULL;
}

static void pz_kb_show(lv_obj_t *ta, lv_keyboard_mode_t mode)
{
    lv_obj_t *kb = sim_kb_get();
    lv_keyboard_set_mode(kb, mode);
    lv_obj_set_size(kb, 240, (mode == LV_KEYBOARD_MODE_NUMBER) ? 120 : 150);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, ta);
    s_pz_kb_ta = ta;
    s_kb_show_ms = lv_tick_get();
    lv_obj_remove_flag(kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(kb);
}

static void pz_interval_apply(void)
{
    if (s_pz_edit_ta == NULL || !lv_obj_is_valid(s_pz_edit_ta))
        return;

    int v = atoi(lv_textarea_get_text(s_pz_edit_ta));
    IOT_SetReportIntervalSec(v);                  /* 内部夹到 5~300、写 NVS、下一轮生效 */
    s_upload_sec = IOT_GetReportIntervalSec();
    pz_interval_show();
}

/* 点数值区域：把当前值放进隐藏输入框，再弹数字键盘 */
static void pz_interval_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    if (s_pz_edit_ta == NULL || !lv_obj_is_valid(s_pz_edit_ta))
        return;

    char buf[16];
    snprintf(buf, sizeof(buf), "%d", s_upload_sec);
    lv_textarea_set_text(s_pz_edit_ta, buf);
    pz_kb_show(s_pz_edit_ta, LV_KEYBOARD_MODE_NUMBER);
}

/* ✔ 提交 / 取消（数字键盘的 READY/CANCEL） */
static void pz_kb_ready_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_READY && code != LV_EVENT_CANCEL)
        return;
    if (lv_screen_active() != guider_ui.peizhi)
        return;

    if (code == LV_EVENT_READY)
        pz_interval_apply();      /* 解析、限幅 5~300 秒 */
    else
        pz_interval_show();       /* 取消：把标签还原成已提交的值 */

    /* 收起后解除绑定并清掉焦点，下一次点击数值区域还能再次弹出键盘 */
    lv_obj_t *kb = sim_kb_get();
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *ta = s_pz_kb_ta;
    if (ta == NULL || !lv_obj_is_valid(ta))
        ta = lv_keyboard_get_textarea(kb);
    if (ta != NULL && lv_obj_is_valid(ta))
        lv_obj_remove_state(ta, LV_STATE_FOCUSED);
    lv_keyboard_set_textarea(kb, NULL);
    s_pz_kb_ta = NULL;
}

/* 点空白处收起键盘 */
static void pz_screen_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    lv_obj_t *kb = sim_kb_get();
    if (lv_obj_has_flag(kb, LV_OBJ_FLAG_HIDDEN))
        pz_close_kb();
}

static void pz_back_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    pz_close_kb();
    nav_to(&guider_ui.Home, &guider_ui.Home_del, &guider_ui.peizhi_del,
           setup_scr_Home, LV_SCR_LOAD_ANIM_OVER_BOTTOM);
}

static void pz_pass_click_cb(lv_event_t *e)
{
    /* 按下/获得焦点/点击都算：覆盖层按钮不一定每次都派发 CLICKED */
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_CLICKED && code != LV_EVENT_PRESSED && code != LV_EVENT_FOCUSED)
        return;
    pz_kb_show(s_pz_pass, LV_KEYBOARD_MODE_TEXT_LOWER);
}

/* 点列表空白等区域：收起键盘 */
static void pz_hide_kb_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    pz_close_kb();
}

/* 透明点击层：文字输入框自己不一定每次发 CLICKED，用按钮盖一层保证能弹键盘 */
static lv_obj_t *pz_make_ta_overlay(lv_obj_t *parent, int x, int y, int w, int h, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_opa(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

static lv_obj_t *pz_make_btn(lv_obj_t *parent, const char *txt, int x, int y, int w, int h,
                             uint32_t color, lv_event_cb_t cb, int ud)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(b, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(b, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(l, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(l);

    if (cb != NULL)
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)(intptr_t)ud);
    return b;
}

static void patch_peizhi(void)
{
    lv_obj_t *scr = guider_ui.peizhi;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;

    /* 网页那边可能刚改过上报间隔（POST /interval）：这个页面每 200ms 对一次，
     * 变了就刷新数字，不用退出重进。正在用键盘编辑时跳过，别把用户输入顶掉。 */
    if (s_pz_interval_lbl != NULL && lv_obj_is_valid(s_pz_interval_lbl) &&
        s_pz_kb_ta != s_pz_edit_ta) {
        int iv = IOT_GetReportIntervalSec();
        if (iv != s_upload_sec) {
            s_upload_sec = iv;
            pz_interval_show();
        }
    }

    if (s_pz_patched != NULL && !lv_obj_is_valid(s_pz_patched))
        s_pz_patched = NULL;
    if (scr == s_pz_patched)
        return;

    if (s_pz_scan_t != NULL) { lv_timer_delete(s_pz_scan_t); s_pz_scan_t = NULL; }
    if (s_pz_conn_t != NULL) { lv_timer_delete(s_pz_conn_t); s_pz_conn_t = NULL; }
    s_pz_status = NULL;
    s_pz_hint = NULL;
    s_pz_list = NULL;
    s_pz_pass = NULL;
    s_pz_slot_btn = NULL;
    s_pz_interval_lbl = NULL;
    s_pz_interval_unit = NULL;
    s_pz_interval_btn = NULL;
    s_pz_edit_ta = NULL;
    s_pz_pass_btn = NULL;
    s_pz_kb_ta = NULL;
    s_pz_sel = -1;
    s_pz_ssid[0] = '\0';
    for (int i = 0; i < PZ_NET_MAX; i++)
        s_pz_rows[i] = NULL;

    IOT_Wifi_ConnectReset();   /* 丢掉上次进来时的连接结果，别一进页面就显示“密码错误” */
    s_upload_sec = IOT_GetReportIntervalSec();   /* 上传间隔显示手表里实际生效的值 */

    /* 返回 + 标题 */
    pz_make_btn(scr, "<", 8, 14, 34, 28, 0x3d8fd6, pz_back_cb, 0);
    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "网络配置");
    lv_obj_set_style_text_font(title, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(title, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);

    /* 右上角槽位小按键：点一下切到下一个槽位（1~5 循环），保存和开关页都用它 */
    {
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", s_wifi_slot);
        s_pz_slot_btn = pz_make_btn(scr, buf, 194, 14, 34, 26, 0xffffff, pz_slot_cb, 0);
        lv_obj_set_style_border_width(s_pz_slot_btn, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_color(s_pz_slot_btn, lv_color_hex(0xcfcfcf), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_t *slot_txt = lv_obj_get_child(s_pz_slot_btn, 0);
        if (slot_txt != NULL)
            lv_obj_set_style_text_color(slot_txt, lv_color_hex(0x1b5e93), LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    /* 连接状态单独一行居中：原来贴右上角会和标题挤在一起，圆屏右上角还会被切掉 */
    s_pz_status = lv_label_create(scr);
    lv_label_set_text(s_pz_status, IOT_Wifi_IsConnected() ? "已连接" : "未连接");
    /* 动态状态/固定提示用平滑小字库（同设计字体 4bpp）；中文 SSID 仍走全字库 */
    lv_obj_set_style_text_font(s_pz_status, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pz_status, lv_color_hex(0x1b5e93), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(s_pz_status, LV_ALIGN_TOP_MID, 0, 46);

    /* 扫描结果列表（可上下滑动） */
    s_pz_list = lv_obj_create(scr);
    lv_obj_set_pos(s_pz_list, 12, 70);
    lv_obj_set_size(s_pz_list, 216, 80);
    lv_obj_set_style_bg_color(s_pz_list, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_pz_list, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_pz_list, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_pz_list, lv_color_hex(0xe0e0e0), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_pz_list, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_pz_list, 3, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_row(s_pz_list, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scroll_dir(s_pz_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_pz_list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_layout(s_pz_list, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_pz_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_event_cb(s_pz_list, pz_hide_kb_cb, LV_EVENT_CLICKED, NULL);

    s_pz_hint = lv_label_create(s_pz_list);
    lv_label_set_text(s_pz_hint, "未扫描");
    lv_obj_set_width(s_pz_hint, LV_PCT(100));
    lv_obj_set_style_text_align(s_pz_hint, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_pz_hint, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pz_hint, lv_color_hex(0x888888), LV_PART_MAIN | LV_STATE_DEFAULT);

    for (int i = 0; i < PZ_NET_MAX; i++) {
        lv_obj_t *row = lv_button_create(s_pz_list);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, 24);
        lv_obj_set_style_bg_opa(row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_radius(row, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_t *lbl = lv_label_create(row);
        lv_label_set_text(lbl, "");
        lv_obj_set_style_text_font(lbl, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(lbl, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_center(lbl);
        lv_obj_add_event_cb(row, pz_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
        s_pz_rows[i] = row;
    }

    /* 密码输入框 */
    s_pz_pass = lv_textarea_create(scr);
    lv_obj_set_pos(s_pz_pass, 12, 156);
    lv_obj_set_size(s_pz_pass, 216, 30);
    lv_textarea_set_one_line(s_pz_pass, true);
    lv_textarea_set_placeholder_text(s_pz_pass, "密码");
    lv_textarea_set_password_mode(s_pz_pass, false);
    lv_obj_set_style_text_font(s_pz_pass, &lv_font_zi16_ui, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pz_pass, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_pz_pass, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_pz_pass, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_pz_pass, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_pz_pass, lv_color_hex(0xe0e0e0), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_pz_pass, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_pz_pass, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_pz_pass, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    s_pz_pass_btn = pz_make_ta_overlay(scr, 12, 156, 216, 30, pz_pass_click_cb);
    /* 输入框本身也接事件（按下/焦点），覆盖层以外的情况也能弹键盘 */
    lv_obj_add_event_cb(s_pz_pass, pz_pass_click_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_pz_pass, pz_pass_click_cb, LV_EVENT_FOCUSED, NULL);

    /* 扫描 / 连接 / 保存 */
    pz_make_btn(scr, "扫描", 12, 190, 64, 30, 0x3498db, pz_scan_cb, 0);
    pz_make_btn(scr, "连接", 88, 190, 64, 30, 0x2ecc71, pz_connect_cb, 0);
    pz_make_btn(scr, "保存", 164, 190, 64, 30, PZ_COLOR_BLUE, pz_save_cb, 0);

    /* 上传间隔：数值只用标签显示，点击由透明按钮触发，键盘编辑隐藏的 textarea */
    lv_obj_t *up_lbl = lv_label_create(scr);
    lv_label_set_text(up_lbl, "上传间隔");
    lv_obj_set_style_text_font(up_lbl, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(up_lbl, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(up_lbl, LV_ALIGN_TOP_LEFT, 12, 228);

    s_pz_interval_lbl = lv_label_create(scr);
    lv_obj_set_pos(s_pz_interval_lbl, 126, 224);
    lv_obj_set_size(s_pz_interval_lbl, 64, 28);
    lv_obj_set_style_text_align(s_pz_interval_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_pz_interval_lbl, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pz_interval_lbl, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(s_pz_interval_lbl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_pz_interval_lbl, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_pz_interval_lbl, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(s_pz_interval_lbl, lv_color_hex(0xe0e0e0), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_pz_interval_lbl, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(s_pz_interval_lbl, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(s_pz_interval_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    pz_interval_show();

    s_pz_interval_btn = pz_make_ta_overlay(scr, 126, 224, 64, 28, pz_interval_click_cb);

    s_pz_interval_unit = lv_label_create(scr);
    lv_label_set_text(s_pz_interval_unit, "秒");
    lv_obj_set_pos(s_pz_interval_unit, 196, 230);
    lv_obj_set_style_text_font(s_pz_interval_unit, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_pz_interval_unit, lv_color_hex(0x333333), LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 隐藏输入框：只给键盘用，不显示在页面上 */
    s_pz_edit_ta = lv_textarea_create(scr);
    lv_obj_set_pos(s_pz_edit_ta, 0, 0);
    lv_obj_set_size(s_pz_edit_ta, 2, 2);
    lv_textarea_set_one_line(s_pz_edit_ta, true);
    lv_textarea_set_max_length(s_pz_edit_ta, 3);
    lv_textarea_set_accepted_chars(s_pz_edit_ta, "0123456789");
    lv_obj_add_flag(s_pz_edit_ta, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_pz_edit_ta, pz_edit_ta_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);

    /* 键盘的 ✔/取消：提交或回退上传间隔 */
    if (!s_pz_kb_hooked) {
        lv_obj_add_event_cb(sim_kb_get(), pz_kb_ready_cb, LV_EVENT_ALL, NULL);
        s_pz_kb_hooked = true;
    }
    lv_obj_add_event_cb(scr, pz_screen_click_cb, LV_EVENT_CLICKED, NULL);

    s_pz_patched = scr;
}

/* 新屏一建好就立即打补丁：不再等 200ms 定时器，避免先显示设计稿默认值再跳变 */
static void patch_screen_now(lv_obj_t *scr)
{
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;

    if (scr == guider_ui.Home)
        patch_home();
    else if (scr == guider_ui.shezhi)
        patch_shezhi();
    else if (scr == guider_ui.wifiledk)
        patch_wifiledk();
    else if (scr == guider_ui.other)
        patch_other();
    else if (scr == guider_ui.bushu)
        patch_bushu();
    else if (scr == guider_ui.sleep)
        patch_sleep();
    else if (scr == guider_ui.zuozhe)
        patch_zuozhe();
    else if (scr == guider_ui.OTAandother)
        patch_otaandother();
    else if (scr == guider_ui.peizhi)
        patch_peizhi();
    else if (scr == guider_ui.xinlv)
        patch_xinlv();
    else if (scr == guider_ui.xueyang)
        patch_xueyang();

    /* 圆屏安全区：补丁改完坐标后再把越界控件平移进来 */
    if (scr != s_safe_scr) {
        clamp_screen_to_safe_area(scr);
        s_safe_scr = scr;
    }

    /* 心率/血氧屏新建出来时，旧 span 指针可能被内存复用，缓存要清掉强制重写 */
    if (scr == guider_ui.xinlv || scr == guider_ui.xueyang)
        meas_span_cache_clear();

    /* 首页时间/日期/温湿度立刻显示真实值 */
    if (scr == guider_ui.Home) {
        home_refresh();
        /* 再把网页设定的文字/图标颜色套一遍：时钟、日期、星期、电量、温湿度、
         * WiFi 图标、电池图标都在这一个函数里统一上色 */
        Wallpaper_ApplyNow();
    }
}

static void patch_timer_cb(lv_timer_t *t)
{
    (void)t;
    lv_obj_t *scr = lv_screen_active();
    if (scr == NULL)
        return;

    if (scr != s_patched_scr) {
        /* 先把离开的屏幕指针清掉，再给新屏幕打补丁 */
        forget_screen(s_patched_scr);

        /* 兜底：任何方式切屏（手势/代码）后键盘都不应该留在新页面上 */
        hide_kb_now();

        /* 真机：滑动导航由 CST816 手势寄存器(lv_ui_handle_gesture)驱动，不再用 XY 位移判定 */
        lv_obj_add_event_cb(scr, hide_kb_on_outside_click, LV_EVENT_CLICKED, NULL);
        /* 屏幕本身禁止滚动：否则拖动会被当成滚动 */
        lv_obj_set_scroll_dir(scr, LV_DIR_NONE);
        mark_children_gesture_bubble(scr);
        s_patched_scr = scr;
    }

    if (scr == guider_ui.shezhi)
        patch_shezhi();
    if (scr == guider_ui.Home)
        patch_home();
    if (scr == guider_ui.wifiledk)
        patch_wifiledk();
    if (scr == guider_ui.other)
        patch_other();
    if (scr == guider_ui.bushu)
        patch_bushu();
    if (scr == guider_ui.sleep)
        patch_sleep();
    if (scr == guider_ui.zuozhe)
        patch_zuozhe();
    if (scr == guider_ui.OTAandother)
        patch_otaandother();
    if (scr == guider_ui.peizhi)
        patch_peizhi();

    ota_ui_poll();   /* 检查版本 / 下载升级的异步结果 */

    /* 圆屏安全区：等上面的补丁把所有控件都建好，再把越界的控件平移进来 */
    if (scr != s_safe_scr) {
        clamp_screen_to_safe_area(scr);
        s_safe_scr = scr;
    }
}

/* ---------- 设置页：检查版本 + OneNET 远程 OTA ---------- */
static void ota_popup_close(void)
{
    if (s_ota_popup != NULL && lv_obj_is_valid(s_ota_popup))
        lv_obj_delete(s_ota_popup);
    s_ota_popup = NULL;
    s_ota_popup_body = NULL;
}

static void ota_popup_ok_cb(lv_event_t *e)
{
    (void)e;
    ota_popup_close();
    lv_ui_note_activity();
}

static void ota_popup_cancel_cb(lv_event_t *e)
{
    (void)e;
    ota_popup_close();
    OTA_CheckReset();
    s_ota_last_check_state = OTA_CHECK_IDLE;
    lv_ui_note_activity();
}

static lv_obj_t *ota_popup_btn(lv_obj_t *parent, int x, int y, int w, int h,
                               const char *text, uint32_t bg, uint32_t fg,
                               lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(btn, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, &lv_font_zi18_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(lbl, lv_color_hex(fg), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(lbl);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    return btn;
}

/* 统一弹窗：标题 18px、正文 16px（全字库，中文不会变方块）、最多两个按钮 */
static lv_obj_t *ota_popup_make(const char *title, const char *body,
                                const char *ok_text, lv_event_cb_t ok_cb,
                                const char *cancel_text, lv_event_cb_t cancel_cb)
{
    ota_popup_close();

    lv_obj_t *p = lv_obj_create(lv_layer_top());
    s_ota_popup = p;
    lv_obj_set_size(p, 204, 176);
    lv_obj_center(p);
    lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(p, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(p, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(p, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(p, 16, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_opa(p, 90, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *t = lv_label_create(p);
    lv_label_set_text(t, title);
    lv_obj_set_pos(t, 14, 12);
    lv_obj_set_size(t, 176, 26);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(t, &lv_font_zi18_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(t, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(t, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(t, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    s_ota_popup_body = lv_label_create(p);
    lv_obj_set_pos(s_ota_popup_body, 14, 44);
    lv_obj_set_size(s_ota_popup_body, 176, 66);
    lv_label_set_long_mode(s_ota_popup_body, LV_LABEL_LONG_WRAP);
    lv_label_set_text(s_ota_popup_body, body);
    lv_obj_set_style_text_align(s_ota_popup_body, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_ota_popup_body, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_ota_popup_body, lv_color_hex(0x475569), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_line_space(s_ota_popup_body, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_ota_popup_body, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_ota_popup_body, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    if (ok_text != NULL && ok_cb != NULL) {
        if (cancel_text != NULL && cancel_cb != NULL) {
            ota_popup_btn(p, 14, 122, 84, 40, ok_text, 0x2195f6, 0xffffff, ok_cb);
            ota_popup_btn(p, 106, 122, 84, 40, cancel_text, 0xe2e8f0, 0x475569, cancel_cb);
        } else {
            ota_popup_btn(p, 38, 120, 128, 42, ok_text, 0x2195f6, 0xffffff, ok_cb);
        }
    }

    lv_obj_move_foreground(p);
    return p;
}

static void ota_status_set(const char *text)
{
    if (s_ota_status_lbl != NULL && lv_obj_is_valid(s_ota_status_lbl))
        lv_label_set_text(s_ota_status_lbl, text);
}

static void ota_upgrade_yes_cb(lv_event_t *e)
{
    (void)e;
    ota_popup_close();
    lv_ui_note_activity();

    if (!OTA_StartUpgradeAsync()) {
        const char *err = OTA_UpgradeError();
        ota_popup_make("升级失败", (err != NULL && err[0] != '\0') ? err : "升级失败",
                       "确定", ota_popup_ok_cb, NULL, NULL);
        OTA_UpgradeReset();
        s_ota_last_upgrade_state = OTA_UPGRADE_IDLE;
        return;
    }

    s_ota_last_upgrade_state = OTA_UPGRADE_RUNNING;
    s_ota_last_progress = -1;
    ota_popup_make("正在升级", "下载中 0%", NULL, NULL, NULL, NULL);
}

static void ota_check_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;
    lv_ui_note_activity();

    if (!IOT_Wifi_IsConnected()) {
        ota_popup_make("检查版本", "请先连接网络", "确定", ota_popup_ok_cb, NULL, NULL);
        return;
    }
    if (OTA_CheckState() == OTA_CHECK_RUNNING)
        return;

    OTA_CheckReset();
    s_ota_last_check_state = OTA_CHECK_IDLE;
    if (!OTA_CheckAsync()) {
        ota_popup_make("检查版本", OTA_CheckError(), "确定", ota_popup_ok_cb, NULL, NULL);
        return;
    }
    ota_status_set("正在检查...");
}

/* 200ms 轮询：把后台任务的检查/下载结果反映到界面 */
static void ota_ui_poll(void)
{
    int cs = OTA_CheckState();
    if (cs != s_ota_last_check_state) {
        s_ota_last_check_state = cs;
        if (cs == OTA_CHECK_AVAILABLE) {
            char body[96];
            char st[64];
            snprintf(body, sizeof(body), "当前 v%s\n最新 v%s",
                     OTA_CurrentVersion(), OTA_CheckTargetVersion());
            snprintf(st, sizeof(st), "发现新版本 v%s", OTA_CheckTargetVersion());
            ota_status_set(st);
            ota_popup_make("发现新版本", body, "升级", ota_upgrade_yes_cb,
                           "取消", ota_popup_cancel_cb);
        } else if (cs == OTA_CHECK_UP_TO_DATE) {
            ota_status_set("已是最新版本");
            ota_popup_make("检查版本", "已是最新版本", "确定", ota_popup_ok_cb, NULL, NULL);
            OTA_CheckReset();
            s_ota_last_check_state = OTA_CHECK_IDLE;
        } else if (cs == OTA_CHECK_FAILED) {
            ota_status_set("检查失败");
            ota_popup_make("检查版本", OTA_CheckError(), "确定", ota_popup_ok_cb, NULL, NULL);
            OTA_CheckReset();
            s_ota_last_check_state = OTA_CHECK_IDLE;
        }
    }

    int us = OTA_UpgradeState();
    if (us != s_ota_last_upgrade_state) {
        s_ota_last_upgrade_state = us;
        if (us == OTA_UPGRADE_FAILED) {
            const char *err = OTA_UpgradeError();
            ota_popup_make("升级失败", (err != NULL && err[0] != '\0') ? err : "升级失败",
                           "确定", ota_popup_ok_cb, NULL, NULL);
            OTA_UpgradeReset();
            s_ota_last_upgrade_state = OTA_UPGRADE_IDLE;
        } else if (us == OTA_UPGRADE_DONE) {
            if (s_ota_popup_body != NULL && lv_obj_is_valid(s_ota_popup_body))
                lv_label_set_text(s_ota_popup_body, "升级完成，设备将重启");
        }
    }

    if (us == OTA_UPGRADE_RUNNING) {
        int pct = OTA_UpgradeProgress();
        if (pct != s_ota_last_progress) {
            s_ota_last_progress = pct;
            char body[48];
            snprintf(body, sizeof(body), "下载中 %d%%", pct);
            if (s_ota_popup_body == NULL || !lv_obj_is_valid(s_ota_popup_body))
                ota_popup_make("正在升级", body, NULL, NULL, NULL, NULL);
            else
                lv_label_set_text(s_ota_popup_body, body);
        }
    }
}

/* ---------- 设置 / 小电视 二级页（覆盖式面板） ---------- */

static void panel_show(lv_obj_t *p)
{
    if (p != NULL && lv_obj_is_valid(p))
        lv_obj_remove_flag(p, LV_OBJ_FLAG_HIDDEN);
}

static void panel_hide_cb(lv_event_t *e)
{
    lv_obj_t *p = (lv_obj_t *)lv_event_get_user_data(e);
    if (p != NULL && lv_obj_is_valid(p))
        lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

static void open_set_panel_cb(lv_event_t *e)
{
    (void)e;
    Music_Stop();
    panel_show(s_set_panel);
}

/* ---- 小电视：单段视频全屏播放（不交接资源，主程序照常运行） ---- */

/* 通用确认弹窗：标题 + “是 / 否”两个按钮 */
static lv_obj_t *s_tv_confirm_popup;
static void (*s_tv_confirm_yes)(void);

static void tv_confirm_close(void)
{
    if (s_tv_confirm_popup != NULL && lv_obj_is_valid(s_tv_confirm_popup))
        lv_obj_del(s_tv_confirm_popup);
    s_tv_confirm_popup = NULL;
    s_tv_confirm_yes = NULL;
}

static void tv_confirm_no_cb(lv_event_t *e)
{
    (void)e;
    tv_confirm_close();
}

static void tv_confirm_yes_cb(lv_event_t *e)
{
    (void)e;
    void (*cb)(void) = s_tv_confirm_yes;
    tv_confirm_close();
    if (cb != NULL)
        cb();
}

/* 弹一个“是否…”确认框 */
static void tv_confirm_show(const char *text, void (*on_yes)(void))
{
    if (s_tv_confirm_popup != NULL && lv_obj_is_valid(s_tv_confirm_popup))
        return;                       /* 已经有一个确认框了，不再叠加 */

    s_tv_confirm_yes = on_yes;

    lv_obj_t *p = lv_obj_create(lv_layer_top());
    s_tv_confirm_popup = p;
    lv_obj_set_size(p, 208, 150);
    lv_obj_center(p);
    lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(p, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(p, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(p, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(p, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_opa(p, 90, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *msg = lv_label_create(p);
    lv_label_set_text(msg, text);
    lv_obj_set_style_text_font(msg, &lv_font_zi20_tv, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(msg, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_pos(msg, 10, 10);
    lv_obj_set_size(msg, 188, 48);

    /* 按钮上下排列、占满整宽：横屏触摸换算有偏差时，
     * 左右并排很容易把“是”点到“否”上（以前因此退不出小电视）。 */
    /* “是” */
    lv_obj_t *b_yes = lv_button_create(p);
    lv_obj_set_pos(b_yes, 14, 64);
    lv_obj_set_size(b_yes, 180, 34);
    lv_obj_set_style_bg_color(b_yes, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(b_yes, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(b_yes, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(b_yes, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(b_yes, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(b_yes, tv_confirm_yes_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l_yes = lv_label_create(b_yes);
    lv_label_set_text(l_yes, "是");
    lv_obj_set_style_text_font(l_yes, &lv_font_zi20_tv, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(l_yes, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(l_yes);

    /* “否” */
    lv_obj_t *b_no = lv_button_create(p);
    lv_obj_set_pos(b_no, 14, 104);
    lv_obj_set_size(b_no, 180, 34);
    lv_obj_set_style_bg_color(b_no, lv_color_hex(0xe2e8f0), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(b_no, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(b_no, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(b_no, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(b_no, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(b_no, tv_confirm_no_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l_no = lv_label_create(b_no);
    lv_label_set_text(l_no, "否");
    lv_obj_set_style_text_font(l_no, &lv_font_zi20_tv, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(l_no, lv_color_hex(0x334155), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(l_no);

    lv_obj_move_foreground(p);
}

/* “是”→ 进入小电视 */
static void tv_enter_confirmed(void)
{
    Music_Stop();     /* 进小电视前先停音乐，别让蜂鸣器和视频一起响 */
    TV_Play();
}

/* “是”→ 退出小电视 */
static void tv_exit_confirmed(void)
{
    TV_Stop();
}

/* 点“小电视”：先弹确认框，点了“是”才进 */
static void open_tv_panel_cb(lv_event_t *e)
{
    (void)e;
    if (TV_Active())
        return;
    lv_ui_note_activity();
    tv_confirm_show("是否要进入小电视", tv_enter_confirmed);
}

/* 长按物理按键1：小电视里弹「是否退出小电视」，点“是”才退。
 * 弹窗按钮上下排列，横屏触摸换算有偏差也不会点到相邻按钮上。 */
void lv_ui_confirm_long_press(void)
{
    lv_ui_note_activity();
    if (!TV_Active())
        return;
    ESP_LOGI("UI", "长按：弹出退出小电视确认");
    tv_confirm_show("是否退出小电视", tv_exit_confirmed);
}

/* 按键2 长按：弹出「是否进入睡眠模式」确认框，点“是”才真正进低功耗 */
static void pwr_sleep_enter_cb(void)
{
    PWR_SleepModeEnter();
}

void lv_ui_prompt_sleep_mode(void)
{
    lv_ui_note_activity();
    if (PWR_SleepModeActive())
        return;
    ESP_LOGI("UI", "长按按键2：弹出进入睡眠模式确认");
    tv_confirm_show("是否进入睡眠模式", pwr_sleep_enter_cb);
}

/* 建一块 240x280 的全屏面板：白底 + 居中标题 + 左上角返回 */
static lv_obj_t *make_panel(lv_obj_t *scr, const char *title)
{
    lv_obj_t *p = lv_obj_create(scr);
    lv_obj_set_pos(p, 0, 0);
    lv_obj_set_size(p, 240, 280);
    lv_obj_set_style_bg_color(p, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(p, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);     /* 默认隐藏，点图标才出来 */

    lv_obj_t *t = lv_label_create(p);
    lv_label_set_text(t, title);
    lv_obj_set_pos(t, 0, 10);
    lv_obj_set_size(t, 240, 30);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(t, &lv_font_zi24_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(t, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *back = lv_button_create(p);
    lv_obj_set_pos(back, 6, 8);
    lv_obj_set_size(back, 40, 32);
    lv_obj_set_style_bg_opa(back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_t *bl = lv_label_create(back);
    lv_label_set_text(bl, LV_SYMBOL_LEFT);
    lv_obj_set_style_text_font(bl, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(bl, lv_color_hex(0x64748b), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(bl);
    lv_obj_add_event_cb(back, panel_hide_cb, LV_EVENT_CLICKED, p);

    return p;
}

/* ---------- 音乐第二页：起风了 / 晴天 ---------- */

static void music_ui_refresh(void)
{
    bool playing  = Music_IsPlaying();
    bool paused   = Music_IsPaused();
    bool finished = Music_IsFinished();
    int  song     = Music_CurrentSong();

    if (s_music_status_lbl != NULL && lv_obj_is_valid(s_music_status_lbl)) {
        if (playing && song >= 0) {
            lv_label_set_text_fmt(s_music_status_lbl, "正在播放：%s", Music_SongName(song));
        } else if (paused && song >= 0) {
            lv_label_set_text_fmt(s_music_status_lbl, "已暂停：%s", Music_SongName(song));
        } else if (finished && song >= 0) {
            lv_label_set_text_fmt(s_music_status_lbl, "播放结束：%s", Music_SongName(song));
        } else if (song >= 0) {
            lv_label_set_text_fmt(s_music_status_lbl, "已选择：%s，点开始播放", Music_SongName(song));
        } else {
            lv_label_set_text(s_music_status_lbl, "先选择歌曲");
        }
    }

    if (s_music_play_lbl != NULL && lv_obj_is_valid(s_music_play_lbl))
        lv_label_set_text(s_music_play_lbl, playing ? "暂停播放" : "开始播放");

    for (int i = 0; i < MUSIC_SONG_COUNT; i++) {
        bool on = (song == i);
        if (s_music_song_btn[i] != NULL && lv_obj_is_valid(s_music_song_btn[i])) {
            lv_obj_set_style_bg_color(s_music_song_btn[i],
                lv_color_hex(on ? 0xdbeafe : 0xeef2f7), LV_PART_MAIN | LV_STATE_DEFAULT);
            /* 正在播放时不允许切歌；暂停/停止/播完后恢复可选 */
            if (playing)
                lv_obj_add_state(s_music_song_btn[i], LV_STATE_DISABLED);
            else
                lv_obj_remove_state(s_music_song_btn[i], LV_STATE_DISABLED);
        }
        if (s_music_song_lbl[i] != NULL && lv_obj_is_valid(s_music_song_lbl[i]))
            lv_obj_set_style_text_color(s_music_song_lbl[i],
                lv_color_hex(on ? 0x1d4ed8 : 0x334155), LV_PART_MAIN | LV_STATE_DEFAULT);
    }
}

static void music_ui_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_music_panel != NULL && lv_obj_is_valid(s_music_panel))
        music_ui_refresh();
}

/* 选歌：播放中按钮是禁用的，这里再兜一层；暂停时可以换歌 */
static void music_song_cb(lv_event_t *e)
{
    if (Music_IsPlaying())
        return;
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (!Music_Select(idx))
        return;
    music_ui_refresh();
}

/* 底部按钮：开始播放 ↔ 暂停播放 */
static void music_play_pause_cb(lv_event_t *e)
{
    (void)e;
    if (Music_IsPlaying())
        Music_Pause();
    else
        Music_Play();     /* 暂停中=继续；播完/未播=从头或开始 */
    music_ui_refresh();
}

static void music_back_stop_cb(lv_event_t *e)
{
    (void)e;
    Music_Stop();
}

static void open_music_panel_cb(lv_event_t *e)
{
    (void)e;
    lv_ui_note_activity();
    if (s_music_panel != NULL && lv_obj_is_valid(s_music_panel))
        panel_show(s_music_panel);
    music_ui_refresh();
}

static void music_make_song_btn(lv_obj_t *panel, int idx, int y)
{
    lv_obj_t *b = lv_button_create(panel);
    lv_obj_set_pos(b, 16, y);
    lv_obj_set_size(b, 208, 52);
    lv_obj_set_style_bg_color(b, lv_color_hex(0xeef2f7), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(b, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(b, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(b, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(b, music_song_cb, LV_EVENT_CLICKED, (void *)(intptr_t)idx);

    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, Music_SongName(idx));
    lv_obj_set_style_text_font(l, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(l, lv_color_hex(0x334155), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(l);

    s_music_song_btn[idx] = b;
    s_music_song_lbl[idx] = l;
}

/* ---------- 第四页：天气（7 天预报 + 温度曲线，移植自参考工程 fs_create_weather） ----------
 *
 * 布局照抄参考工程：每天一列 100px、横向滚动，100×100 的天气图标缩到 55%，
 * 下面是中文描述、最高/最低温、两条温度折线，最下面日期，右上角刷新键。
 * 为 240×280 的小屏只改了两处：整体下移 42px 让出标题栏，视口高度压到 218。
 *
 * 这页用亮色背景（浅天蓝 #EEF6FF）。weather_icons.c 已做亮色适配：
 * 黑底改成页面底色、白色云雪改成亮蓝色，所以不会出现黑方块。
 */

#define WX_COL_W     100                          /* 每天一列 */
#define WX_CONTENT_W (WX_COL_W * WX_DAYS)         /* 700 */
#define WX_VIEW_Y    42                           /* 标题栏下方 */
#define WX_VIEW_H    218                          /* 视口高度 */
#define WX_BAND_TOP  96                           /* 温度曲线区上边界（内容坐标） */
#define WX_BAND_BOT  176                          /* 下边界 */

static void wx_refill(void);
static void wx_update_hint(void);

/* 温度 → y：温度越高越靠上 */
static lv_coord_t wx_temp_y(float t, float tmin, float tmax)
{
    if (tmax - tmin < 0.5f)
        return (WX_BAND_TOP + WX_BAND_BOT) / 2;

    float k = (t - tmin) / (tmax - tmin);
    if (k < 0.0f) k = 0.0f;
    if (k > 1.0f) k = 1.0f;
    return (lv_coord_t)(WX_BAND_BOT - k * (WX_BAND_BOT - WX_BAND_TOP));
}

/* 按当前数据重画整张图（十几个控件，只在数据变化时调） */
static void wx_refill(void)
{
    if (s_wx_content == NULL || !lv_obj_is_valid(s_wx_content))
        return;

    lv_obj_clean(s_wx_content);
    lv_obj_scroll_to_x(lv_obj_get_parent(s_wx_content), 0, LV_ANIM_OFF);

    wx_day_t d[WX_DAYS];
    int n = Weather_GetDays(d, WX_DAYS);

    if (n <= 0) {
        /* 没数据：给一句人话，别只留黑屏 */
        lv_obj_t *l = lv_label_create(s_wx_content);
        lv_label_set_text(l, "还没有天气数据\n点右上角的圆圈刷新");
        lv_obj_set_style_text_font(l, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(l, lv_color_hex(0x64748b), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_pos(l, 0, 78);
        lv_obj_set_size(l, 240, 60);
        return;
    }

    /* 全局温度范围（上下各留 2℃，曲线不会贴边） */
    float gmax = d[0].tmax, gmin = d[0].tmin;
    for (int i = 1; i < n; i++) {
        if (d[i].tmax > gmax) gmax = d[i].tmax;
        if (d[i].tmin < gmin) gmin = d[i].tmin;
    }
    gmax += 2.0f;
    gmin -= 2.0f;
    if (gmax - gmin < 4.0f)
        gmax = gmin + 4.0f;

    static lv_point_precise_t hi_pts[WX_DAYS];
    static lv_point_precise_t lo_pts[WX_DAYS];

    for (int i = 0; i < n; i++) {
        int x0 = i * WX_COL_W;
        int cx = x0 + WX_COL_W / 2;
        char buf[16];

        /* 图标：100×100 缩到 55px；scale 按对象中心缩，所以 y=-22 才落在 0..55。
         * weather_icons.c 已把黑底改成页面底色，图标本身已适配亮色页面。 */
        lv_obj_t *img = lv_image_create(s_wx_content);
        lv_obj_set_size(img, 100, 100);
        lv_obj_set_pos(img, x0, -22);
        lv_image_set_src(img, &weather_img_dsc[Weather_CodeIcon(d[i].code)]);
        lv_image_set_scale(img, 140);            /* 256 = 100%，140 ≈ 55% */
        lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);

        /* 中文描述 */
        lv_obj_t *desc = lv_label_create(s_wx_content);
        lv_label_set_text(desc, Weather_CodeText(d[i].code));
        lv_obj_set_style_text_font(desc, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(desc, lv_color_hex(0x334155), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_align(desc, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_pos(desc, x0, 56);
        lv_obj_set_size(desc, WX_COL_W, 20);

        /* 折线取样点 */
        lv_coord_t yh = wx_temp_y(d[i].tmax, gmin, gmax);
        lv_coord_t yl = wx_temp_y(d[i].tmin, gmin, gmax);
        hi_pts[i].x = cx;
        hi_pts[i].y = yh;
        lo_pts[i].x = cx;
        lo_pts[i].y = yl;

        /* 最高温（暖黄，压在点上方） */
        snprintf(buf, sizeof(buf), "%d°", (int)lroundf(d[i].tmax));
        lv_obj_t *th = lv_label_create(s_wx_content);
        lv_label_set_text(th, buf);
        lv_obj_set_style_text_font(th, &lv_font_montserrat_14, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(th, lv_color_hex(0xd97706), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_align(th, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_pos(th, cx - 16, yh - 19);
        lv_obj_set_size(th, 32, 18);

        /* 最低温（冷蓝，挂在点下方） */
        snprintf(buf, sizeof(buf), "%d°", (int)lroundf(d[i].tmin));
        lv_obj_t *tl = lv_label_create(s_wx_content);
        lv_label_set_text(tl, buf);
        lv_obj_set_style_text_font(tl, &lv_font_montserrat_14, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(tl, lv_color_hex(0x2563eb), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_align(tl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_pos(tl, cx - 16, yl + 4);
        lv_obj_set_size(tl, 32, 18);

        /* 日期 11/03 */
        lv_obj_t *dl = lv_label_create(s_wx_content);
        lv_label_set_text(dl, d[i].date);
        lv_obj_set_style_text_font(dl, &lv_font_montserrat_14, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(dl, lv_color_hex(0x64748b), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_align(dl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_pos(dl, x0, 198);
        lv_obj_set_size(dl, WX_COL_W, 18);
    }

    /* 两条温度折线 */
    lv_obj_t *lh = lv_line_create(s_wx_content);
    lv_line_set_points(lh, hi_pts, n);
    lv_obj_set_style_line_width(lh, 3, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_line_color(lh, lv_color_hex(0xf59e0b), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_line_rounded(lh, true, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_flag(lh, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *ll = lv_line_create(s_wx_content);
    lv_line_set_points(ll, lo_pts, n);
    lv_obj_set_style_line_width(ll, 3, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_line_color(ll, lv_color_hex(0x3b82f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_line_rounded(ll, true, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_flag(ll, LV_OBJ_FLAG_CLICKABLE);

    /* 折线最后创建 = 画在最上层，和参考工程一致（线会盖住图标边角） */
}

/* 底部一行状态：正在拉 / 拉失败 / 上次更新时间 */
static void wx_update_hint(void)
{
    if (s_wx_hint == NULL || !lv_obj_is_valid(s_wx_hint))
        return;

    /* 城市由网页按经纬度反查后下发。这里只能用全量 CJK 字体（zi16_cjk）显示：
     * 24px 的 zi24_ota 是「只用到的字」的子集，城市名里的“海”“北”之类会变方块，
     * 所以标题保持「天气」，城市放在这一行。 */
    char city[WX_CITY_MAX] = "";
    Weather_GetCity(city, sizeof(city));

    char buf[128] = "";
    switch (Weather_State()) {
    case WX_FETCHING:
        if (city[0] != '\0')
            snprintf(buf, sizeof(buf), "%s · 正在获取天气…", city);
        else
            snprintf(buf, sizeof(buf), "正在获取天气…");
        break;
    case WX_ERR_NO_WIFI: snprintf(buf, sizeof(buf), "WiFi 没连上，先连网再刷新"); break;
    case WX_ERR_HTTP:    snprintf(buf, sizeof(buf), "获取失败，点右上角重试"); break;
    case WX_ERR_PARSE:   snprintf(buf, sizeof(buf), "数据解析失败，稍后再试"); break;
    case WX_OK: {
        char when[32];
        uint32_t up = Weather_UpdatedAt();
        if (up != 0) {
            time_t t = (time_t)up;
            struct tm tmv;
            localtime_r(&t, &tmv);
            snprintf(when, sizeof(when), "%02d:%02d 更新", tmv.tm_hour, tmv.tm_min);
        } else {
            snprintf(when, sizeof(when), "已更新");
        }
        if (city[0] != '\0')
            snprintf(buf, sizeof(buf), "%s · %s", city, when);
        else
            snprintf(buf, sizeof(buf), "%s", when);
        break;
    }
    default:
        snprintf(buf, sizeof(buf), "点右上角刷新");
        break;
    }

    if (strcmp(buf, s_wx_hint_last) == 0)
        return;
    snprintf(s_wx_hint_last, sizeof(s_wx_hint_last), "%s", buf);
    lv_label_set_text(s_wx_hint, buf);
}

/* 500ms 轮询：版本号变了才重画（HTTP 任务只改数据，不碰 LVGL） */
static void wx_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_wx_panel == NULL || !lv_obj_is_valid(s_wx_panel))
        return;
    if (lv_obj_has_flag(s_wx_panel, LV_OBJ_FLAG_HIDDEN))
        return;                                  /* 没打开就不画，省 CPU */

    uint32_t v = Weather_Version();
    if (v != s_wx_ver_seen) {
        s_wx_ver_seen = v;
        wx_refill();
    }
    wx_update_hint();
}

static void wx_refresh_cb(lv_event_t *e)
{
    (void)e;
    lv_ui_note_activity();
    Weather_Refresh(true);
    wx_update_hint();
}

static void open_wx_panel_cb(lv_event_t *e)
{
    (void)e;
    lv_ui_note_activity();
    Music_Stop();                                /* 和设置页一样：进来就把歌停了 */

    if (s_set_panel != NULL && lv_obj_is_valid(s_set_panel))
        lv_obj_add_flag(s_set_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_music_panel != NULL && lv_obj_is_valid(s_music_panel))
        lv_obj_add_flag(s_music_panel, LV_OBJ_FLAG_HIDDEN);
    if (s_wx_panel == NULL || !lv_obj_is_valid(s_wx_panel))
        return;

    lv_obj_remove_flag(s_wx_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_wx_panel);

    s_wx_ver_seen = Weather_Version();           /* 这次自己画，别让定时器再画一遍 */
    wx_refill();
    wx_update_hint();

    /* 30 分钟内不重复拉；没数据/过期才真的发请求 */
    Weather_Refresh(false);
}

/* 天气面板：亮色背景 + 标题栏（返回 / 天气 / 刷新）+ 横向滚动图表 + 底部状态 */
static void wx_panel_create(lv_obj_t *scr)
{
    lv_obj_t *p = lv_obj_create(scr);
    lv_obj_set_pos(p, 0, 0);
    lv_obj_set_size(p, 240, 280);
    /* 亮色天气页：浅天蓝底，和首页/设置页风格统一 */
    lv_obj_set_style_bg_color(p, lv_color_hex(0xeef6ff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(p, LV_GRAD_DIR_NONE, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(p, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(p, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);      /* 点图标才出来 */

    /* 返回 */
    lv_obj_t *back = lv_button_create(p);
    lv_obj_set_pos(back, 4, 6);
    lv_obj_set_size(back, 40, 30);
    lv_obj_set_style_bg_opa(back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(back, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_t *bl = lv_label_create(back);
    /* 用 montserrat 画符号：设计字体 24px 是纯汉字子集，没有 LV_SYMBOL_LEFT
     * 的字形（U+F104），用它会画成豆腐块 */
    lv_label_set_text(bl, "<");
    lv_obj_set_style_text_font(bl, &lv_font_montserrat_24, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(bl, lv_color_hex(0x475569), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(bl);
    lv_obj_add_event_cb(back, panel_hide_cb, LV_EVENT_CLICKED, p);

    /* 标题 */
    lv_obj_t *title = lv_label_create(p);
    lv_label_set_text(title, "天气");
    lv_obj_set_pos(title, 0, 8);
    lv_obj_set_size(title, 240, 28);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(title, &lv_font_zi24_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(title, lv_color_hex(0x1f2937), LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 刷新（圆圈箭头） */
    lv_obj_t *rf = lv_button_create(p);
    lv_obj_set_pos(rf, 198, 6);
    lv_obj_set_size(rf, 36, 30);
    lv_obj_set_style_bg_opa(rf, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(rf, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(rf, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_t *rfl = lv_label_create(rf);
    lv_label_set_text(rfl, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(rfl, &lv_font_montserrat_24, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(rfl, lv_color_hex(0x475569), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(rfl);
    lv_obj_add_event_cb(rf, wx_refresh_cb, LV_EVENT_CLICKED, NULL);

    /* 图表视口：只有这一层能横向滚，内容 700 宽 */
    lv_obj_t *view = lv_obj_create(p);
    lv_obj_set_pos(view, 0, WX_VIEW_Y);
    lv_obj_set_size(view, 240, WX_VIEW_H);
    lv_obj_set_style_bg_opa(view, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(view, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(view, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(view, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scrollbar_mode(view, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(view, LV_DIR_HOR);
    lv_obj_set_scroll_snap_x(view, LV_SCROLL_SNAP_NONE);

    s_wx_content = lv_obj_create(view);
    lv_obj_set_pos(s_wx_content, 0, 0);
    lv_obj_set_size(s_wx_content, WX_CONTENT_W, WX_VIEW_H);
    lv_obj_set_style_bg_opa(s_wx_content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_wx_content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_wx_content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_wx_content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_flag(s_wx_content, LV_OBJ_FLAG_SCROLLABLE);   /* 由外层视口滚动 */

    /* 底部状态条 */
    s_wx_hint = lv_label_create(p);
    lv_label_set_text(s_wx_hint, "");
    lv_obj_set_pos(s_wx_hint, 0, 260);
    lv_obj_set_size(s_wx_hint, 240, 18);
    lv_obj_set_style_text_align(s_wx_hint, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_wx_hint, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_wx_hint, lv_color_hex(0x64748b), LV_PART_MAIN | LV_STATE_DEFAULT);
    s_wx_hint_last[0] = '\0';

    s_wx_panel = p;

    if (s_wx_timer == NULL)
        s_wx_timer = lv_timer_create(wx_timer_cb, 500, NULL);
}

static void patch_otaandother(void)
{
    lv_obj_t *scr = guider_ui.OTAandother;
    if (scr == NULL || !lv_obj_is_valid(scr))
        return;
    if (s_ota_patched != NULL && !lv_obj_is_valid(s_ota_patched))
        s_ota_patched = NULL;
    if (scr == s_ota_patched)
        return;

    /* ---------- 第一页：图标/文字的位置尺寸全按设计稿（setup_scr_OTAandother.c），
     * 这里只负责挂点击事件，不再搬动控件 ---------- */
    if (guider_ui.OTAandother_imgbtn_2 != NULL && lv_obj_is_valid(guider_ui.OTAandother_imgbtn_2)) {
        lv_obj_add_flag(guider_ui.OTAandother_imgbtn_2, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(guider_ui.OTAandother_imgbtn_2, open_set_panel_cb, LV_EVENT_CLICKED, NULL);
    }
    if (guider_ui.OTAandother_imgbtn_3 != NULL && lv_obj_is_valid(guider_ui.OTAandother_imgbtn_3)) {
        lv_obj_add_flag(guider_ui.OTAandother_imgbtn_3, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(guider_ui.OTAandother_imgbtn_3, open_tv_panel_cb, LV_EVENT_CLICKED, NULL);
    }
    if (guider_ui.OTAandother_imgbtn_4 != NULL && lv_obj_is_valid(guider_ui.OTAandother_imgbtn_4)) {
        lv_obj_add_flag(guider_ui.OTAandother_imgbtn_4, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(guider_ui.OTAandother_imgbtn_4, open_music_panel_cb, LV_EVENT_CLICKED, NULL);
    }

    /* ---------- 天气入口：设计稿第 4 格（右下）。
     * GUI Guider 还没把这两个控件导出（setup_scr_OTAandother.c 里只有 3 格），
     * 这里按同样尺寸补建：图标 70×60 @(135,151)、文字 85×24 @(128,224)，
     * 和音乐那格左右对称。以后导出里带了 imgbtn_5/label_4，这里就不重复建。 ---------- */
    if (guider_ui.OTAandother_imgbtn_5 == NULL) {
        lv_obj_t *wimg = lv_image_create(scr);
        lv_obj_set_pos(wimg, 135, 151);
        lv_obj_set_size(wimg, 70, 60);
        lv_obj_add_flag(wimg, LV_OBJ_FLAG_CLICKABLE);
        lv_image_set_src(wimg, &_tianqi_RGB565A8_70x60);
        guider_ui.OTAandother_imgbtn_5 = wimg;

        lv_obj_t *wlb = lv_label_create(scr);
        lv_obj_set_pos(wlb, 128, 224);
        lv_obj_set_size(wlb, 85, 24);
        lv_label_set_text(wlb, "天气");
        lv_label_set_long_mode(wlb, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_border_width(wlb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(wlb, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_font(wlb, &lv_font_zi18_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_align(wlb, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(wlb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_all(wlb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(wlb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        guider_ui.OTAandother_label_4 = wlb;
    }
    if (guider_ui.OTAandother_imgbtn_5 != NULL && lv_obj_is_valid(guider_ui.OTAandother_imgbtn_5)) {
        lv_obj_add_flag(guider_ui.OTAandother_imgbtn_5, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(guider_ui.OTAandother_imgbtn_5, open_wx_panel_cb, LV_EVENT_CLICKED, NULL);
    }

    /* ---------- 第二页：设置内容（版本 / 检查更新 / 状态） ---------- */
    s_set_panel = make_panel(scr, "设置");

    s_ota_ver_lbl = lv_label_create(s_set_panel);
    lv_obj_set_pos(s_ota_ver_lbl, 10, 62);
    lv_obj_set_size(s_ota_ver_lbl, 220, 30);
    lv_obj_set_style_text_align(s_ota_ver_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_ota_ver_lbl, &lv_font_zi24_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_ota_ver_lbl, lv_color_hex(0x475569), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_ota_ver_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_ota_ver_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_ota_ver_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "当前版本 v%s", OTA_CurrentVersion());
        lv_label_set_text(s_ota_ver_lbl, buf);
    }

    lv_obj_t *btn = lv_button_create(s_set_panel);
    lv_obj_set_pos(btn, 48, 118);
    lv_obj_set_size(btn, 144, 52);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(btn, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(btn, ota_check_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *bl2 = lv_label_create(btn);
    lv_label_set_text(bl2, "检查版本");
    lv_obj_set_style_text_font(bl2, &lv_font_zi24_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(bl2, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(bl2);

    s_ota_status_lbl = lv_label_create(s_set_panel);
    lv_obj_set_pos(s_ota_status_lbl, 10, 190);
    lv_obj_set_size(s_ota_status_lbl, 220, 60);
    lv_obj_set_style_text_align(s_ota_status_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_ota_status_lbl, &lv_font_zi24_ota, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_ota_status_lbl, lv_color_hex(0x94a3b8), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_ota_status_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_ota_status_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_ota_status_lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_label_set_text(s_ota_status_lbl, "");

    /* ---------- 第三页：音乐（起风了 / 晴天） ---------- */
    s_music_panel = make_panel(scr, "音乐");

    music_make_song_btn(s_music_panel, MUSIC_SONG_QIFENGLE, 62);
    music_make_song_btn(s_music_panel, MUSIC_SONG_QINGTIAN, 126);

    s_music_status_lbl = lv_label_create(s_music_panel);
    lv_obj_set_pos(s_music_status_lbl, 10, 188);
    lv_obj_set_size(s_music_status_lbl, 220, 24);
    lv_obj_set_style_text_align(s_music_status_lbl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(s_music_status_lbl, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(s_music_status_lbl, lv_color_hex(0x64748b), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_label_set_text(s_music_status_lbl, "先选择歌曲");

    lv_obj_t *music_play = lv_button_create(s_music_panel);
    lv_obj_set_pos(music_play, 48, 222);
    lv_obj_set_size(music_play, 144, 38);
    lv_obj_set_style_bg_color(music_play, lv_color_hex(0x2195f6), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(music_play, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(music_play, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(music_play, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(music_play, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(music_play, music_play_pause_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *music_play_lbl = lv_label_create(music_play);
    lv_label_set_text(music_play_lbl, "开始播放");
    lv_obj_set_style_text_font(music_play_lbl, &lv_font_zi16_cjk, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(music_play_lbl, lv_color_white(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_center(music_play_lbl);
    s_music_play_lbl = music_play_lbl;

    /* make_panel 的返回按钮是第二个子对象：返回时顺便停音乐 */
    lv_obj_t *music_back = lv_obj_get_child(s_music_panel, 1);
    if (music_back != NULL)
        lv_obj_add_event_cb(music_back, music_back_stop_cb, LV_EVENT_CLICKED, NULL);

    if (s_music_timer == NULL)
        s_music_timer = lv_timer_create(music_ui_timer_cb, 250, NULL);

    /* ---------- 第四页：天气（7 天预报） ---------- */
    wx_panel_create(scr);
    /* 顺手在后台预取一次：有缓存且不旧时 Weather_Refresh(false) 会直接返回，
     * 不会每次都发请求；没网/没数据时只更新状态条文字，不阻塞界面。 */
    Weather_Refresh(false);

    s_ota_patched = scr;
}

/* ---------- 数字键盘（GUI Guider 2.0.1 没生成，这里补一个） ---------- */
static lv_obj_t *s_kb;

/* 自建数字键盘布局：在数字键盘基础上加了 “/”（血压 120/80）和 “.”（血糖小数），
 * 右上角退格、右下角确认；其它数字键保持常规布局 */
static const char *s_kb_num_map[] = {
    "1", "2", "3", LV_SYMBOL_BACKSPACE, "\n",
    "4", "5", "6", "/", "\n",
    "7", "8", "9", ".", "\n",
    "0", "00", "000", LV_SYMBOL_OK, "\n",
    ""
};

/* 控制表必须非空（LVGL 9 的 lv_keyboard_update_ctrl_map 会直接 memcpy 它）；
 * 16 个按键：宽度 1、点击触发、不重复（低位是宽度，不能为 0） */
static const lv_buttonmatrix_ctrl_t s_kb_ctrl_map[] = {
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
    1 | LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT,
};

lv_obj_t *sim_kb_get(void)
{
    if (s_kb == NULL) {
        s_kb = lv_keyboard_create(lv_layer_top());
        lv_obj_set_size(s_kb, 240, 120);
        lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
        /* 覆盖这个键盘实例的 NUMBER 布局：界面里点输入框时切到的就是这张带 “/” 的表 */
        lv_keyboard_set_map(s_kb, LV_KEYBOARD_MODE_NUMBER, s_kb_num_map, s_kb_ctrl_map);
        lv_keyboard_set_mode(s_kb, LV_KEYBOARD_MODE_NUMBER);
        /* 白色半透明键盘：让键盘下面的数值/页面内容能透出来 */
        lv_obj_set_style_opa(s_kb, 190, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_color(s_kb, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(s_kb, 200, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(s_kb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(s_kb, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        /* 按键：白底灰字、浅灰描边 */
        lv_obj_set_style_bg_color(s_kb, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(s_kb, 255, LV_PART_ITEMS | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(s_kb, lv_color_hex(0x333333), LV_PART_ITEMS | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(s_kb, 1, LV_PART_ITEMS | LV_STATE_DEFAULT);
        lv_obj_set_style_border_color(s_kb, lv_color_hex(0xdddddd), LV_PART_ITEMS | LV_STATE_DEFAULT);
        lv_obj_set_style_radius(s_kb, 6, LV_PART_ITEMS | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(s_kb, 0, LV_PART_ITEMS | LV_STATE_DEFAULT);
        /* 按下/已确认键：浅蓝底 */
        lv_obj_set_style_bg_color(s_kb, lv_color_hex(0xd9ecff), LV_PART_ITEMS | LV_STATE_PRESSED);
        lv_obj_set_style_bg_color(s_kb, lv_color_hex(0x19a5ff), LV_PART_ITEMS | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(s_kb, lv_color_white(), LV_PART_ITEMS | LV_STATE_CHECKED);
        lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_event_cb(s_kb, kb_event_cb, LV_EVENT_ALL, NULL);
    }
    return s_kb;
}

void lv_ui_init(void)
{
    /* 创建所有屏幕并加载 Home（GUI Guider 的 setup_ui 内部完成） */
    setup_ui(&guider_ui);
    /* 补一个数字键盘，并回填 GUI Guider 漏导出的 g_kb_top_layer（bushu 输入框依赖它） */
    guider_ui.g_kb_top_layer = sim_kb_get();
    /* 首页壁纸/字色（NVS + storage 分区）先就位，下面第一次打补丁就能直接用上，
     * 避免开机先按设计稿黑色渲染一帧、1 秒后才跳到自定义颜色 */
    Wallpaper_Init();
    /* 首屏立刻打补丁 + 安全区平移 + 状态刷新，避免开机先显示一帧设计稿默认值 */
    patch_screen_now(guider_ui.Home);
    /* 每 200ms 检查一次当前屏幕，新的屏幕树补上 GESTURE_BUBBLE（屏幕会被 auto_del 重建） */
    lv_timer_create(patch_timer_cb, 200, NULL);
    /* 网页文字消息：100ms 轮询一次，收到就在 GUI 线程亮屏并弹窗 */
    lv_timer_create(msg_poll_timer_cb, 100, NULL);
    /* 首页状态：WiFi 图标显示与否、日期/星期跟随系统时间 */
    lv_timer_create(ui_home_status_timer, 1000, NULL);
    /* 自动检测心率血氧：读 NVS 开关状态 + 每秒检查是否到 15 分钟 */
    auto_load();
    lv_timer_create(auto_meas_timer_cb, 1000, NULL);
    /* 自动息屏：读 NVS 开关、注册触摸活动回调、每秒检查一次 */
    autoblank_load();
    step_goal_load();   /* 目标步数：从 NVS 读回，步数页重建时回填到输入框 */
    sleep_thr_load();   /* 睡眠阈值（小时）：设置页回显用 */
    /* 久坐提醒：读 NVS（开始/暂停、间隔、剩余秒数），每秒倒计时检查 */
    sed_load();
    lv_timer_create(sed_tick_cb, 1000, NULL);
    /* 深度睡眠页的数字每秒刷一次（弹窗没开时这个回调立刻返回，几乎不耗 CPU） */
    lv_timer_create(sleep_deep_timer_cb, 1000, NULL);
    /* 久坐弹窗的间歇蜂鸣：100ms 极性切换，弹窗“关闭”后停 */
    lv_timer_create(sed_alarm_beep_timer_cb, 100, NULL);
    /* 健康预警：500ms 轮询报警文案，有就弹窗 */
    lv_timer_create(alert_poll_cb, 500, NULL);
    /* OneNET OTA：当前固件标记有效 + 打印版本 */
    OTA_Init();

    /* 内存快照：内部 RAM 紧张时最先出问题的是 LVGL 和 WiFi，PSRAM 基本用不完 */
    ESP_LOGI("mem", "内部RAM 剩余 %u 字节（最大连续块 %u），PSRAM 剩余 %u 字节",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    s_last_act_ms = lv_tick_get();
    lv_indev_t *indev = lv_indev_get_next(NULL);
    if (indev != NULL)
        lv_indev_add_event_cb(indev, watch_indev_event_cb, LV_EVENT_PRESSED, NULL);
    lv_timer_create(autoblank_timer_cb, 1000, NULL);
    /* 所有已保存的 WiFi 都连不上时弹「未连接 WiFi」：500ms 轮一次标志位 */
    lv_timer_create(wifi_popup_poll_cb, 500, NULL);
}

void lv_ui_on_page_changed(PageID page)
{
    /* 真机导航由 CST816 手势 / nav_to 驱动，屏幕已随 nav_to 切换；ui.c 的 UI_SetPage 只用于
     * 同步测量状态（meas_track_screen），这里不重复切屏，避免与滑动动画打架。 */
    (void)page;

    /* 页面重建会把壁纸/字色冲掉：这里立刻补，别等 1 秒巡检（否则会闪一下默认图） */
    Wallpaper_OnPageChanged();
}

/* 心率/血氧数值 span 统一入口：数字用设计稿 24px 字体；占位提示也用 24px（“加载中”用专门生成的
 * 24px 小字库，因为设计稿字体里没有这三个字形）。这个函数每帧都会被调用，内容和字体没变就不重复刷。 */
static void meas_span_set(lv_obj_t *grp, lv_span_t *span, const char *txt, bool ui_font)
{
    if (grp == NULL || span == NULL || !lv_obj_is_valid(grp))
        return;

    /* 找这个 span 自己的缓存槽：每帧心率和血氧各调一次，必须分开记，
     * 共用一个槽位会互相冲掉（见 s_meas_span_slot 处的说明）。 */
    int slot = -1;
    for (int i = 0; i < MEAS_SPAN_SLOTS; i++) {
        if (s_meas_span_slot[i] == span) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        for (int i = 0; i < MEAS_SPAN_SLOTS; i++) {
            if (s_meas_span_slot[i] == NULL) {
                slot = i;
                break;
            }
        }
    }
    if (slot < 0)
        slot = 0;   /* 槽位不够时退化为 0 号，只是退化成"总是重写"，不会画错 */

    if (s_meas_span_slot[slot] == span &&
        s_meas_span_slot_font[slot] == ui_font &&
        strcmp(s_meas_span_slot_txt[slot], txt) == 0)
        return;

    s_meas_span_slot[slot] = span;
    s_meas_span_slot_font[slot] = ui_font;
    snprintf(s_meas_span_slot_txt[slot], sizeof(s_meas_span_slot_txt[slot]), "%s", txt);

    lv_style_set_text_font(lv_span_get_style(span),
                           ui_font ? &lv_font_ZiTiQuanWeiJunHeiW22_24 : &lv_font_zi24_loading);
    lv_span_set_text(span, txt);
    lv_spangroup_refr_mode(grp);
}

void lv_ui_refresh_all(PageID page, MeasState meas, bool need_full, bool need_meas_partial)
{
    (void)need_full;
    (void)need_meas_partial;

    /* 这两个 span 只存在于心率屏 / 血氧屏上。
     * 本函数由主循环每 4ms 调一次，而 lv_obj_is_valid() 会递归遍历整棵控件树
     * （lv_obj.c: obj_valid_child 逐层递归所有屏幕的所有子节点）。在首页、菜单、设置页上
     * 判断这些 span 是否有效毫无意义，却要每秒做上千次全树遍历 —— 纯白跑。
     * 这里先用 lv_screen_active()（只读 display->act_scr，常数时间）挡掉，
     * 只有在心率/血氧屏上才继续往下走。切回该屏时 meas_span_cache_clear() 会强制重写一次。 */
    lv_obj_t *act = lv_screen_active();
    if (act != guider_ui.xinlv && act != guider_ui.xueyang)
        return;

    char buf[32];
    /* 显示条件用**当前屏幕指针**，不能用 page 枚举：
     * 滑动切页走 swipe_nav→nav_to，不调 UI_SetPage，page 会停在旧值
     *（滑到主页时被 meas_track_screen 设成 PAGE_MAIN，滑回心率页没人改回来），
     * 于是 page == PAGE_HR_SPO2 永远为 false，数值就一直不刷新、停在 "--"。
     * 函数开头已经用 act 挡过非测量屏，这里再判断一次即可。 */
    bool hr_view = (act == guider_ui.xinlv || act == guider_ui.xueyang) ||
                   g_health.auto_measuring || g_health.auto_result;

    /* 手动测量时"加载中"只给**当前正在测的那个指标**：
     *   测心率 → 心率显示加载中，血氧继续显示上次的值
     *   测血氧 → 血氧显示加载中，心率继续显示上次的值
     * 这样既满足"点了开始要有反应"，又不会把另一个指标抹成 --。
     * 自动检测（auto_measuring）不参与，免得后台检测时把屏幕刷成加载中。 */
    bool manual_run   = (meas == MEAS_RUNNING) && !g_health.auto_measuring;
    bool hr_loading   = manual_run && (Health_GetMeasTarget() == MEAS_TARGET_HR)   && !g_health.meas_hr_seen;
    bool spo2_loading = manual_run && (Health_GetMeasTarget() == MEAS_TARGET_SPO2) && !g_health.meas_spo2_seen;

    /* 心率页：有值显示 “154 次/分”（一行放得下）；本轮还没出数显示“加载中”；没有数据就 “--” */
    if (hr_view && lv_obj_is_valid(guider_ui.xinlv_spangroup_2)) {
        if (!hr_loading && g_health.heart_rate > 0 && vital_fresh(g_health.heart_rate_time)) {
            snprintf(buf, sizeof(buf), "%d 次/分", g_health.heart_rate);
            meas_span_set(guider_ui.xinlv_spangroup_2, guider_ui.xinlv_spangroup_2_span, buf, true);
        } else if (hr_loading) {
            meas_span_set(guider_ui.xinlv_spangroup_2, guider_ui.xinlv_spangroup_2_span, "加载中", false);
        } else {
            meas_span_set(guider_ui.xinlv_spangroup_2, guider_ui.xinlv_spangroup_2_span, "--", true);
        }
    }

    /* 血氧页：同理，“100%” 也保持一行 */
    if (hr_view && lv_obj_is_valid(guider_ui.xueyang_spangroup_2)) {
        if (!spo2_loading && g_health.spo2 > 0 && vital_fresh(g_health.spo2_time)) {
            snprintf(buf, sizeof(buf), "%d%%", g_health.spo2);
            meas_span_set(guider_ui.xueyang_spangroup_2, guider_ui.xueyang_spangroup_2_span, buf, true);
        } else if (spo2_loading) {
            meas_span_set(guider_ui.xueyang_spangroup_2, guider_ui.xueyang_spangroup_2_span, "加载中", false);
        } else {
            meas_span_set(guider_ui.xueyang_spangroup_2, guider_ui.xueyang_spangroup_2_span, "--", true);
        }
    }

    /* "X 分钟前"：每分钟才变一次。缓存"标签指针 + 文本"，挡住 4ms 级的重复写；
     * 切页会重建屏幕、标签指针变化，这时缓存必须作废，否则新标签会一直空着。 */
    {
        static lv_obj_t *s_hr_last = NULL, *s_spo2_last = NULL;
        static char s_hr_cache[24], s_spo2_cache[24];
        char ago[24];

        if (s_hr_ago_lbl != s_hr_last) {
            s_hr_last = s_hr_ago_lbl;
            s_hr_cache[0] = '\0';
        }
        if (s_hr_ago_lbl != NULL && lv_obj_is_valid(s_hr_ago_lbl)) {
            /* 正在测（显示"加载中"）时别挂"X分钟前"，那是旧值的时间，会自相矛盾 */
            fmt_ago_text(ago, sizeof(ago), hr_loading ? 0u : g_health.heart_rate_time);
            if (strcmp(ago, s_hr_cache) != 0) {
                snprintf(s_hr_cache, sizeof(s_hr_cache), "%s", ago);
                lv_label_set_text(s_hr_ago_lbl, ago);
            }
        }

        if (s_spo2_ago_lbl != s_spo2_last) {
            s_spo2_last = s_spo2_ago_lbl;
            s_spo2_cache[0] = '\0';
        }
        if (s_spo2_ago_lbl != NULL && lv_obj_is_valid(s_spo2_ago_lbl)) {
            fmt_ago_text(ago, sizeof(ago), spo2_loading ? 0u : g_health.spo2_time);
            if (strcmp(ago, s_spo2_cache) != 0) {
                snprintf(s_spo2_cache, sizeof(s_spo2_cache), "%s", ago);
                lv_label_set_text(s_spo2_ago_lbl, ago);
            }
        }
    }
}
