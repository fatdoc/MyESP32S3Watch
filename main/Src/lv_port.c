/*
 * LVGL 显示 flush（RGB565 → LCD）与触摸指针设备。
 */
#include "Inc/lv_port.h"      /* LV_PORT_TICK_MS 宏 */
#include "Inc/lv_ui.h"        /* lv_ui_init 构建界面 */
#include "Inc/lcd_init.h"     /* LCD_W、LCD_H 分辨率 */
#include "Inc/lcd.h"          /* LCD_BlitRGB565 刷屏 */
#include "Inc/cst816.h"       /* CST816_Instance、读触点 */
#include <string.h>           /* 预留：缓冲清零等 */
#include "esp_heap_caps.h"    /* heap_caps_malloc 指定 PSRAM */
#include "esp_log.h"          /* 触摸调试日志 */
#include "lvgl.h"             /* lv_init、display、indev API */

/* 面板物理高 284、LVGL 逻辑高 240，横屏换算触摸时要补这个差（见下面的 touch 回调） */
#define LCD_PANEL_SLACK 40

/* 旋转暂存：小电视横屏时整屏转一次再刷（240×284 够用） */
static uint16_t *s_rot_buf;

/* LVGL 给显示驱动准备的公共旋转函数（Linux fbdev / SDL 驱动都直接调它）。
 * lvgl.h 没有导出这个头，这里按原签名声明一下。 */
extern void lv_draw_sw_rotate(const void * src, void * dest, int32_t src_width, int32_t src_height,
                              int32_t src_stride, int32_t dest_stride,
                              lv_display_rotation_t rotation, lv_color_format_t color_format);

/* LVGL 要求：把 area 内像素刷到屏上后必须调 flush_ready */
static void disp_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
	/* 小电视横屏：LVGL 只换了逻辑分辨率，像素要我们自己转。
	 * 好处是地址窗口仍是竖屏那套（含 +20 硬件偏移），不会出现填不满/错位。
	 *
	 * 落点不能自己写公式：90° 和 270° 的贴法不一样（一个是「上→右」，一个是「下→右」），
	 * 算错时整屏刷新看着正常，但时钟那种小脏区会被贴错位置，屏上留一格残影。
	 * 这里直接用 LVGL 自己的 lv_display_rotate_area()——它和 lv_draw_sw_rotate() 的
	 * 像素方向、lv_indev 的触摸换算是同一套坐标，90/270 都不会错。 */
	lv_display_rotation_t rot = lv_display_get_rotation(disp);
	if (rot == LV_DISPLAY_ROTATION_90 || rot == LV_DISPLAY_ROTATION_270) {
		if (s_rot_buf == NULL)
			s_rot_buf = (uint16_t *)heap_caps_malloc((size_t)LCD_W * LCD_H * sizeof(uint16_t),
			                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
		if (s_rot_buf != NULL) {
			int32_t w = area->x2 - area->x1 + 1;
			int32_t h = area->y2 - area->y1 + 1;
			lv_area_t ra = *area;

			lv_draw_sw_rotate(px_map, s_rot_buf, w, h, w * 2, h * 2, rot, LV_COLOR_FORMAT_RGB565);
			lv_display_rotate_area(disp, &ra);   /* 逻辑区 → 物理区（转完宽高互换：h × w） */

			LCD_BlitRGB565((uint16_t)ra.x1, (uint16_t)ra.y1,
			               (uint16_t)ra.x2, (uint16_t)ra.y2, s_rot_buf);
			lv_display_flush_ready(disp);
			return;
		}
	}

	int32_t x1 = area->x1;    /* 脏区左列（逻辑坐标） */
	int32_t y1 = area->y1;    /* 脏区顶行 */
	int32_t x2 = area->x2;    /* 脏区右列（含） */
	int32_t y2 = area->y2;    /* 脏区底行（含） */
	LCD_BlitRGB565((uint16_t)x1, (uint16_t)y1, (uint16_t)x2, (uint16_t)y2, (const uint16_t *)px_map); /* RGB565 小端经 SPI 写入 GRAM */
	lv_display_flush_ready(disp); /* 通知 LVGL 可发起下一帧 flush */
}

/* 手掌盖屏检测参数。
 * CST816 只有单点坐标（GestureID / FingerNum / X / Y），**没有接触面积或压力寄存器**，
 * 所以"整只手掌贴满屏幕"没法直接测。这里用"同一位置按住几乎不动"来近似：
 * 正常点按、滑动切页、拖亮度滑块都不会满足——它们的位移远超 PALM_MAX_MOVE。 */
#define PALM_HOLD_MS   200    /* 按住多久算手掌盖屏（毫秒）：实测 200ms 手感最好 */
/* 允许的偏移：当前坐标与"按下那一刻"的直线距离上限（**不是帧间抖动**）。
 * 超过它说明用户在滑动/拖滑块，不该判成盖屏。
 * 屏幕 240×280，24px ≈ 宽度的 10%。手掌接触面积大，芯片算出的质心漂移比指尖明显，
 * 若真机上怎么按都不触发，可以先把它放宽到 40~60 试试。 */
#define PALM_MAX_MOVE  24

/* LVGL 输入设备轮询回调：读 CST816 填 data + 触摸调试打印（定位后可删） */
static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
	(void)indev;              /* 未使用多 indev 区分参数 */
	static uint8_t  s_dbg_last_finger = 0xFF; /* 上次触点状态：仅变化沿打印，避免 4ms 刷屏 */
	static uint32_t s_dbg_next_ms = 0;        /* 心跳打印节流时间戳 */
	/* 手掌盖屏：一次按压的"起点 + 是否已触发"状态 */
	static bool       s_hold_active = false;
	static bool       s_palm_fired  = false;
	static uint32_t   s_hold_ms     = 0;
	static lv_coord_t s_hold_x      = 0;
	static lv_coord_t s_hold_y      = 0;
	uint8_t finger = CST816_Get_FingerNum(); /* 触点个数寄存器 */
	if (finger > 0 && finger != 0xFF) { /* 有指且非芯片无效码 */
		CST816_Get_XY_AXIS(); /* 读 X/Y 写入全局 CST816_Instance */
		data->point.x = (lv_coord_t)CST816_Instance.X_Pos; /* 传给 LVGL 逻辑横坐标 */
		data->point.y = (lv_coord_t)CST816_Instance.Y_Pos; /* 纵坐标 */
		data->state = LV_INDEV_STATE_PRESSED; /* 按下态，列表可滚动 */

		/* 手掌盖屏：同一位置按住不动超过 PALM_HOLD_MS 就息屏，每次按压只触发一次 */
		if (!s_hold_active) {
			s_hold_active = true;
			s_palm_fired  = false;
			s_hold_ms     = lv_tick_get();
			s_hold_x      = data->point.x;
			s_hold_y      = data->point.y;
		} else if (!s_palm_fired) {
			lv_coord_t dx = data->point.x - s_hold_x;
			lv_coord_t dy = data->point.y - s_hold_y;
			if (dx < 0) dx = (lv_coord_t)(-dx);
			if (dy < 0) dy = (lv_coord_t)(-dy);
			if (dx <= PALM_MAX_MOVE && dy <= PALM_MAX_MOVE &&
			    lv_tick_elaps(s_hold_ms) >= PALM_HOLD_MS) {
				s_palm_fired = true;
				lv_ui_palm_cover();
			}
		}
	} else {
		s_hold_active = false;              /* 松手：下次按下重新计时 */
		data->state = LV_INDEV_STATE_RELEASED; /* 无触摸：释放 */
	}

	/* 小电视横屏时 LVGL 会按 rotation 换算触摸点，但它以为面板短边是 240，
	 * 实际物理高 284 → 差 40 像素，这里补回来，否则确认框的按钮点不中。 */
	lv_display_rotation_t rot = lv_display_get_rotation(lv_display_get_default());
	if (rot == LV_DISPLAY_ROTATION_90)
		data->point.y -= LCD_PANEL_SLACK;
	else if (rot == LV_DISPLAY_ROTATION_270)
		data->point.x += LCD_PANEL_SLACK;

	/* 调试：按下/松开各打一次 */
	if (finger != s_dbg_last_finger) {
		s_dbg_last_finger = finger;
		if (data->state == LV_INDEV_STATE_PRESSED)
			ESP_LOGI("TOUCHDBG", "PRESS finger=%u x=%u y=%u",
			         (unsigned)finger, (unsigned)data->point.x, (unsigned)data->point.y);
		else
			ESP_LOGI("TOUCHDBG", "RELEASE finger=%u", (unsigned)finger);
	}
	/* 调试：每秒一次 CST816_DebugDump()（读多个寄存器 + 串口打印）已移除。
	 * 它会占用 I2C 总线并让 UART 持续发包，定位完触控问题后就该关掉；
	 * 需要排查时把下面两行注释恢复即可。
	 *   s_dbg_next_ms = lv_tick_get();
	 *   CST816_DebugDump();
	 */
	(void)s_dbg_next_ms;
}

/* 无 PSRAM 时条带高度：行数 × 行宽 × 2 字节为 partial buffer 大小 */
#define DRAW_BUF_FALLBACK_LINES 72

void lv_port_init(void)
{
	const size_t full_sz = (size_t)LCD_W * (size_t)LCD_H * sizeof(uint16_t); /* 全屏缓冲字节数 */
	uint16_t *draw_buf = (uint16_t *)heap_caps_malloc(full_sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); /* 尝试 PSRAM */
	size_t draw_sz = full_sz; /* 当前选用的缓冲字节数 */
	static uint16_t s_fb[LCD_W * DRAW_BUF_FALLBACK_LINES]; /* 片内静态 fallback */
	if (!draw_buf) {          /* PSRAM 分配失败 */
		draw_buf = s_fb;      /* 改用条带缓冲 */
		draw_sz = sizeof(s_fb); /* partial 模式较小缓冲 */
	}

	lv_init();                /* 初始化 LVGL 内核 */
	lv_display_t *disp = lv_display_create(LCD_W, 280); /* GUI 页面都是 240x280；用 284 会在边缘多出 4 行底色（首页蓝线/睡眠白线） */
	lv_display_set_flush_cb(disp, disp_flush); /* 注册刷图回调 */
	lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565); /* 与 LCD 一致 */
	lv_display_set_buffers(disp, draw_buf, NULL, draw_sz, LV_DISPLAY_RENDER_MODE_PARTIAL); /* 单缓冲 partial 渲染 */

	lv_indev_t *indev = lv_indev_create(); /* 创建输入设备对象 */
	lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER); /* 指针类（触摸） */
	lv_indev_set_read_cb(indev, touch_read_cb); /* 注册读触摸 */
	lv_timer_set_period(lv_indev_get_read_timer(indev), LV_PORT_TICK_MS); /* 轮询周期与主循环对齐 */
	lv_indev_set_scroll_limit(indev, 4);  /* 更容易进入滚动，减轻“拖不动”感 */
	lv_indev_set_scroll_throw(indev, 4);  /* 降低减速，让快速滑动保留更多甩动速度 */

	lv_theme_t *th = lv_theme_default_init(
		disp,
		lv_palette_main(LV_PALETTE_BLUE),   /* 主题主色 */
		lv_palette_main(LV_PALETTE_RED),    /* 副色/强调 */
		true,                                /* true 为深色主题 */
		&lv_font_montserrat_16);           /* 默认字体 */
	lv_display_set_theme(disp, th);       /* 应用到 display */

	lv_ui_init();             /* 创建各页面 screen 与控件 */
}
