/*
* Copyright 2026 NXP
* NXP Proprietary. This software is owned or controlled by NXP and may only be used strictly in
* accordance with the applicable license terms. By expressly accepting such terms or by downloading, installing,
* activating and/or otherwise using the software, you are agreeing that you have read, and that you agree to
* comply with and are bound by, such license terms.  If you do not agree to be bound by the applicable license
* terms, then you may not retain, install, activate or otherwise use the software.
*/

#include "lvgl.h"
#include <stdio.h>
#include "gui_guider.h"
#include "events_init.h"
#include "widgets_init.h"
#include "custom.h"



int sleep_digital_clock_1_min_value = 0;
int sleep_digital_clock_1_hour_value = 0;
int sleep_digital_clock_1_sec_value = 0;
void setup_scr_sleep(lv_ui *ui)
{
    //Write codes sleep
    ui->sleep = lv_obj_create(NULL);
    lv_obj_set_size(ui->sleep, 240, 280);
    lv_obj_set_scrollbar_mode(ui->sleep, LV_SCROLLBAR_MODE_OFF);

    //Write style for sleep, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->sleep, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->sleep, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->sleep, LV_GRAD_DIR_NONE, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_src(ui->sleep, &_DkaH08nQDu_small_RGB565A8_240x280, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_opa(ui->sleep, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_recolor(ui->sleep, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_recolor_opa(ui->sleep, 42, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes sleep_animimg_1
    ui->sleep_animimg_1 = lv_animimg_create(ui->sleep);
    lv_obj_set_pos(ui->sleep_animimg_1, 69, 45);
    lv_obj_set_size(ui->sleep_animimg_1, 96, 93);
    /* sim 补丁：本工程 LVGL 9 的 lv_animimg_set_src 只有 3 个参数 */
    lv_animimg_set_src(ui->sleep_animimg_1, (const void **) sleep_animimg_1_imgs, 1);
    lv_animimg_set_duration(ui->sleep_animimg_1, 30*1);
    lv_animimg_set_repeat_count(ui->sleep_animimg_1, LV_ANIM_REPEAT_INFINITE);
    lv_image_set_src(ui->sleep_animimg_1, sleep_animimg_1_imgs[0]);

    //Write codes sleep_digital_clock_1
    static bool sleep_digital_clock_1_timer_enabled = false;
    ui->sleep_digital_clock_1 = lv_label_create(ui->sleep);
    lv_obj_set_pos(ui->sleep_digital_clock_1, 54, 153);
    lv_obj_set_size(ui->sleep_digital_clock_1, 129, 34);
    lv_label_set_text(ui->sleep_digital_clock_1, "0:00:00");
    if (!sleep_digital_clock_1_timer_enabled) {
        lv_timer_create(sleep_digital_clock_1_timer, 1000, NULL);
        sleep_digital_clock_1_timer_enabled = true;
    }

    //Write style for sleep_digital_clock_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_radius(ui->sleep_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->sleep_digital_clock_1, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->sleep_digital_clock_1, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->sleep_digital_clock_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->sleep_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->sleep_digital_clock_1, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->sleep_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->sleep_digital_clock_1, 7, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->sleep_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui->sleep_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->sleep_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->sleep_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes sleep_spangroup_1
    ui->sleep_spangroup_1 = lv_spangroup_create(ui->sleep);
    lv_obj_set_pos(ui->sleep_spangroup_1, 92, 11);
    lv_obj_set_size(ui->sleep_spangroup_1, 51, 30);
    lv_spangroup_set_align(ui->sleep_spangroup_1, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->sleep_spangroup_1, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->sleep_spangroup_1, LV_SPAN_MODE_BREAK);
    //create span
    ui->sleep_spangroup_1_span = lv_spangroup_new_span(ui->sleep_spangroup_1);
    lv_span_set_text(ui->sleep_spangroup_1_span, "睡眠\n");
    lv_style_set_text_color(lv_span_get_style(ui->sleep_spangroup_1_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->sleep_spangroup_1_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->sleep_spangroup_1_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_sleep_spangroup_1_main_main_default
    static lv_style_t style_sleep_spangroup_1_main_main_default;
    ui_init_style(&style_sleep_spangroup_1_main_main_default);

    lv_style_set_border_width(&style_sleep_spangroup_1_main_main_default, 0);
    lv_style_set_radius(&style_sleep_spangroup_1_main_main_default, 0);
    lv_style_set_bg_opa(&style_sleep_spangroup_1_main_main_default, 0);
    lv_style_set_pad_top(&style_sleep_spangroup_1_main_main_default, 0);
    lv_style_set_pad_right(&style_sleep_spangroup_1_main_main_default, 0);
    lv_style_set_pad_bottom(&style_sleep_spangroup_1_main_main_default, 0);
    lv_style_set_pad_left(&style_sleep_spangroup_1_main_main_default, 0);
    lv_style_set_shadow_width(&style_sleep_spangroup_1_main_main_default, 0);
    lv_obj_add_style(ui->sleep_spangroup_1, &style_sleep_spangroup_1_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->sleep_spangroup_1);

    //Write codes sleep_btn_1
    ui->sleep_btn_1 = lv_button_create(ui->sleep);
    lv_obj_set_pos(ui->sleep_btn_1, 184, 211);
    lv_obj_set_size(ui->sleep_btn_1, 38, 32);
    ui->sleep_btn_1_label = lv_label_create(ui->sleep_btn_1);
    lv_label_set_text(ui->sleep_btn_1_label, "" LV_SYMBOL_BARS " ");
    lv_label_set_long_mode(ui->sleep_btn_1_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(ui->sleep_btn_1_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(ui->sleep_btn_1, 0, LV_STATE_DEFAULT);
    lv_obj_set_width(ui->sleep_btn_1_label, LV_PCT(100));

    //Write style for sleep_btn_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->sleep_btn_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->sleep_btn_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->sleep_btn_1, 5, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->sleep_btn_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->sleep_btn_1, lv_color_hex(0xc0c0c0), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->sleep_btn_1, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->sleep_btn_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->sleep_btn_1, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes sleep_btn_2
    ui->sleep_btn_2 = lv_button_create(ui->sleep);
    lv_obj_set_pos(ui->sleep_btn_2, 104, 208);
    lv_obj_set_size(ui->sleep_btn_2, 38, 32);
    ui->sleep_btn_2_label = lv_label_create(ui->sleep_btn_2);
    lv_label_set_text(ui->sleep_btn_2_label, " " LV_SYMBOL_PLAY " ");
    lv_label_set_long_mode(ui->sleep_btn_2_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(ui->sleep_btn_2_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(ui->sleep_btn_2, 0, LV_STATE_DEFAULT);
    lv_obj_set_width(ui->sleep_btn_2_label, LV_PCT(100));

    //Write style for sleep_btn_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->sleep_btn_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->sleep_btn_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->sleep_btn_2, 5, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->sleep_btn_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->sleep_btn_2, lv_color_hex(0xc0c0c0), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->sleep_btn_2, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->sleep_btn_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->sleep_btn_2, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes sleep_btn_3
    ui->sleep_btn_3 = lv_button_create(ui->sleep);
    lv_obj_set_pos(ui->sleep_btn_3, 104, 211);
    lv_obj_set_size(ui->sleep_btn_3, 38, 32);
    ui->sleep_btn_3_label = lv_label_create(ui->sleep_btn_3);
    lv_label_set_text(ui->sleep_btn_3_label, "" LV_SYMBOL_PAUSE " ");
    lv_label_set_long_mode(ui->sleep_btn_3_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(ui->sleep_btn_3_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(ui->sleep_btn_3, 0, LV_STATE_DEFAULT);
    lv_obj_set_width(ui->sleep_btn_3_label, LV_PCT(100));

    //Write style for sleep_btn_3, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->sleep_btn_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->sleep_btn_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->sleep_btn_3, 5, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->sleep_btn_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->sleep_btn_3, lv_color_hex(0xc0c0c0), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->sleep_btn_3, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->sleep_btn_3, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->sleep_btn_3, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);

    //The custom code of sleep.


    //Update current screen layout.
    lv_obj_update_layout(ui->sleep);

    //Init events for screen.
    events_init_sleep(ui);
}
