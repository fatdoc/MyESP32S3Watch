/*
* Copyright 2026 NXP
* NXP Proprietary. This software is owned or controlled by NXP and may only be used strictly in
* accordance with the applicable license terms. By expressly accepting such terms or by downloading, installing,
* activating and/or otherwise using the software, you are agreeing that you have read, and that you agree to
* comply with and are bound by, such license terms.  If you do not agree to be bound by the applicable license
* terms, then you may not retain, install, activate or otherwise use the software.
*/

#ifndef GUI_GUIDER_H
#define GUI_GUIDER_H
#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"


typedef struct
{
  
	lv_obj_t *other;
	bool other_del;
	lv_obj_t *other_spangroup_1;
	lv_span_t *other_spangroup_1_span;
	lv_obj_t *other_img_1;
	lv_obj_t *other_img_2;
	lv_obj_t *other_img_3;
	lv_obj_t *other_spangroup_2;
	lv_span_t *other_spangroup_2_span;
	lv_obj_t *other_spangroup_3;
	lv_span_t *other_spangroup_3_span;
	lv_obj_t *other_ta_1;
	lv_obj_t *other_ta_2;
	lv_obj_t *other_label_1;
	lv_obj_t *other_label_2;
	lv_obj_t *shezhi;
	bool shezhi_del;
	lv_obj_t *shezhi_img_1;
	lv_obj_t *shezhi_spangroup_2;
	lv_span_t *shezhi_spangroup_2_span;
	lv_obj_t *shezhi_imgbtn_1;
	lv_obj_t *shezhi_imgbtn_1_label;
	lv_obj_t *shezhi_imgbtn_2;
	lv_obj_t *shezhi_imgbtn_2_label;
	lv_obj_t *shezhi_imgbtn_3;
	lv_obj_t *shezhi_imgbtn_3_label;
	lv_obj_t *shezhi_imgbtn_4;
	lv_obj_t *shezhi_imgbtn_4_label;
	lv_obj_t *shezhi_spangroup_3;
	lv_span_t *shezhi_spangroup_3_span;
	lv_obj_t *shezhi_spangroup_4;
	lv_span_t *shezhi_spangroup_4_span;
	lv_obj_t *shezhi_spangroup_5;
	lv_span_t *shezhi_spangroup_5_span;
	lv_obj_t *shezhi_spangroup_6;
	lv_span_t *shezhi_spangroup_6_span;
	lv_obj_t *shezhi_spangroup_7;
	lv_span_t *shezhi_spangroup_7_span;
	lv_obj_t *shezhi_imgbtn_5;
	lv_obj_t *shezhi_imgbtn_5_label;
	lv_obj_t *Home;
	bool Home_del;
	lv_obj_t *Home_digital_clock_1;
	lv_obj_t *Home_spangroup_6;
	lv_span_t *Home_spangroup_6_span;
	lv_obj_t *Home_spangroup_5;
	lv_span_t *Home_spangroup_5_span;
	lv_obj_t *Home_spangroup_4;
	lv_span_t *Home_spangroup_4_span;
	lv_obj_t *Home_spangroup_3;
	lv_span_t *Home_spangroup_3_span;
	lv_obj_t *Home_spangroup_2;
	lv_span_t *Home_spangroup_2_span;
	lv_obj_t *Home_img_2;
	lv_obj_t *Home_img_1;
	lv_obj_t *Home_spangroup_1;
	lv_span_t *Home_spangroup_1_span;
	lv_obj_t *wifiledk;
	bool wifiledk_del;
	lv_obj_t *wifiledk_img_1;
	lv_obj_t *wifiledk_sw_1;
	lv_obj_t *wifiledk_spangroup_1;
	lv_span_t *wifiledk_spangroup_1_span;
	lv_obj_t *wifiledk_slider_1;
	lv_obj_t *wifiledk_label_1;
	lv_obj_t *xinlv;
	bool xinlv_del;
	lv_obj_t *xinlv_img_1;
	lv_obj_t *xinlv_img_2;
	lv_obj_t *xinlv_spangroup_1;
	lv_span_t *xinlv_spangroup_1_span;
	lv_obj_t *xinlv_spangroup_2;
	lv_span_t *xinlv_spangroup_2_span;
	lv_obj_t *xueyang;
	bool xueyang_del;
	lv_obj_t *xueyang_img_1;
	lv_obj_t *xueyang_spangroup_1;
	lv_span_t *xueyang_spangroup_1_span;
	lv_obj_t *xueyang_img_2;
	lv_obj_t *xueyang_spangroup_2;
	lv_span_t *xueyang_spangroup_2_span;
	lv_obj_t *bushu;
	bool bushu_del;
	lv_obj_t *bushu_ta_1;
	lv_obj_t *bushu_spangroup_2;
	lv_span_t *bushu_spangroup_2_span;
	lv_obj_t *bushu_spangroup_1;
	lv_span_t *bushu_spangroup_1_span;
	lv_obj_t *bushu_spangroup_3;
	lv_span_t *bushu_spangroup_3_span;
	lv_obj_t *bushu_arc_1;
	lv_obj_t *sleep;
	bool sleep_del;
	lv_obj_t *sleep_animimg_1;
	lv_obj_t *sleep_digital_clock_1;
	lv_obj_t *sleep_spangroup_1;
	lv_span_t *sleep_spangroup_1_span;
	lv_obj_t *sleep_btn_1;
	lv_obj_t *sleep_btn_1_label;
	lv_obj_t *sleep_btn_2;
	lv_obj_t *sleep_btn_2_label;
	lv_obj_t *sleep_btn_3;
	lv_obj_t *sleep_btn_3_label;
	/* 新增页面：久坐提醒 + 设置/OTA 占位页（GUI Guider 新增，2026-11-02） */
	lv_obj_t *zuozhe;
	bool zuozhe_del;
	lv_obj_t *zuozhe_spangroup_1;
	lv_span_t *zuozhe_spangroup_1_span;
	lv_obj_t *zuozhe_img_1;
	lv_obj_t *OTAandother;
	bool OTAandother_del;
	lv_obj_t *OTAandother_label_1;
	lv_obj_t *OTAandother_imgbtn_2;
	lv_obj_t *OTAandother_label_2;
	lv_obj_t *OTAandother_imgbtn_3;
	lv_obj_t *OTAandother_label_3;
	lv_obj_t *OTAandother_imgbtn_4;
	/* 天气入口（设计稿第 4 格）：GUI Guider 还没导出这两个控件，
	 * 由 lv_ui_guider.c 的 patch_otaandother() 按同样尺寸补建；
	 * 以后导出里带了它们，这里会被同名成员覆盖，patch 发现非空就不再建。 */
	lv_obj_t *OTAandother_imgbtn_5;
	lv_obj_t *OTAandother_label_4;
	/* sim 补丁：配置页（联网 + 上传间隔），GUI Guider 里暂时是空屏幕 */
	lv_obj_t *peizhi;
	bool peizhi_del;
	/* sim 补丁：导出的 ta_event_cb 需要该成员（原头文件里缺失） */
	lv_obj_t *g_kb_top_layer;
}lv_ui;

typedef void (*ui_setup_scr_t)(lv_ui * ui);

void ui_init_style(lv_style_t * style);

void ui_load_scr_animation(lv_ui *ui, lv_obj_t ** new_scr, bool new_scr_del, bool * old_scr_del, ui_setup_scr_t setup_scr,
                           lv_screen_load_anim_t anim_type, uint32_t time, uint32_t delay, bool is_clean, bool auto_del);

void ui_animation(void * var, uint32_t duration, int32_t delay, int32_t start_value, int32_t end_value, lv_anim_path_cb_t path_cb,
                  uint32_t repeat_cnt, uint32_t repeat_delay, uint32_t playback_time, uint32_t playback_delay,
                  lv_anim_exec_xcb_t exec_cb, lv_anim_start_cb_t start_cb, lv_anim_completed_cb_t ready_cb, lv_anim_deleted_cb_t deleted_cb);


void init_scr_del_flag(lv_ui *ui);

void setup_bottom_layer(void);

void setup_ui(lv_ui *ui);

void video_play(lv_ui *ui);

void init_keyboard(lv_ui *ui);

extern lv_ui guider_ui;


void setup_scr_other(lv_ui *ui);
void setup_scr_shezhi(lv_ui *ui);
void setup_scr_Home(lv_ui *ui);
void setup_scr_wifiledk(lv_ui *ui);
void setup_scr_xinlv(lv_ui *ui);
void setup_scr_xueyang(lv_ui *ui);
void setup_scr_bushu(lv_ui *ui);
void setup_scr_sleep(lv_ui *ui);
void setup_scr_zuozhe(lv_ui *ui);
void setup_scr_OTAandother(lv_ui *ui);
/* sim 补丁：配置页 */
void setup_scr_peizhi(lv_ui *ui);
LV_IMAGE_DECLARE(_zuozhe_RGB565A8_93x80);
LV_IMAGE_DECLARE(_shezhi_RGB565A8_70x60);
LV_IMAGE_DECLARE(_dianshi_RGB565A8_69x62);
LV_IMAGE_DECLARE(_music_RGB565A8_70x60);
/* 天气入口图标：设计稿第 4 格（GUI Guider 还没导出，由 lv_ui_guider.c 的 patch 补建） */
LV_IMAGE_DECLARE(_tianqi_RGB565A8_70x60);
LV_IMAGE_DECLARE(_zhibiao_RGB565A8_59x62);
LV_IMAGE_DECLARE(_xueya_RGB565A8_46x45);
LV_IMAGE_DECLARE(_tan_RGB565A8_57x49);
LV_IMAGE_DECLARE(_alarm_RGB565A8_59x51);
LV_IMAGE_DECLARE(_a6c4595c9d52bfb5f5f37fbec1ece6b6_RGB565A8_56x43);
LV_IMAGE_DECLARE(_xinlv_RGB565A8_69x52);
LV_IMAGE_DECLARE(_sleep_RGB565A8_55x45);
LV_IMAGE_DECLARE(_yundong_RGB565A8_56x45);
LV_IMAGE_DECLARE(_pysis_RGB565A8_55x49);
LV_IMAGE_DECLARE(_wifi_RGB565A8_35x30);
LV_IMAGE_DECLARE(_Battery_RGB565A8_42x21);
LV_IMAGE_DECLARE(_wifi_RGB565A8_78x79);
LV_IMAGE_DECLARE(_a6c4595c9d52bfb5f5f37fbec1ece6b6_RGB565A8_113x100);
LV_IMAGE_DECLARE(_41905fa26b96cc15a397b14f18fd82cd_RGB565A8_133x41);
LV_IMAGE_DECLARE(_xinlv_RGB565A8_104x105);
LV_IMAGE_DECLARE(_fei_RGB565A8_59x37);

LV_IMAGE_DECLARE(_DkaH08nQDu_small_RGB565A8_240x280);
LV_IMAGE_DECLARE(sleep_animimg_1sleep12);
/* sim 补丁：主页/步数页背景改成内嵌图片后需要这两个声明（导出只给了文件路径） */
LV_IMAGE_DECLARE(_b_2efd3f96c940c3cfd8d58c0afacdae9a_RGB565A8_240x280);
LV_IMAGE_DECLARE(_80cff2e0f481caf9d6304e5893d30f6a_RGB565A8_240x280);

LV_FONT_DECLARE(lv_font_ZiTiQuanWeiJunHeiW22_24)
LV_FONT_DECLARE(lv_font_ZiTiQuanWeiJunHeiW22_18)
LV_FONT_DECLARE(lv_font_ZiTiQuanWeiJunHeiW22_12)
LV_FONT_DECLARE(lv_font_ZiTiQuanWeiJunHeiW22_16)
LV_FONT_DECLARE(lv_font_ZiTiQuanWeiJunHeiW22_50)
LV_FONT_DECLARE(lv_font_montserratMedium_16)
LV_FONT_DECLARE(lv_font_montserratMedium_12)
LV_FONT_DECLARE(lv_font_zi22_sed)
LV_FONT_DECLARE(lv_font_zi18_sed)
LV_FONT_DECLARE(lv_font_zi18_ota)



#ifdef __cplusplus
}
#endif
#endif
