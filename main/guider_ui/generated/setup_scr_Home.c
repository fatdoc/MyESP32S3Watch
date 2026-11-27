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



int Home_digital_clock_1_min_value = 25;
int Home_digital_clock_1_hour_value = 11;
int Home_digital_clock_1_sec_value = 50;
void setup_scr_Home(lv_ui *ui)
{
    //Write codes Home
    ui->Home = lv_obj_create(NULL);
    lv_obj_set_size(ui->Home, 240, 280);
    lv_obj_set_scrollbar_mode(ui->Home, LV_SCROLLBAR_MODE_OFF);

    //Write style for Home, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->Home, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->Home, lv_color_hex(0x00a1ff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->Home, LV_GRAD_DIR_NONE, LV_PART_MAIN|LV_STATE_DEFAULT);
    /* sim 补丁：导出写的是外部文件路径，模拟器里没有，改为内嵌图片资源 */
    lv_obj_set_style_bg_image_src(ui->Home, &_b_2efd3f96c940c3cfd8d58c0afacdae9a_RGB565A8_240x280, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_opa(ui->Home, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_recolor_opa(ui->Home, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes Home_digital_clock_1
    static bool Home_digital_clock_1_timer_enabled = false;
    ui->Home_digital_clock_1 = lv_label_create(ui->Home);
    lv_obj_set_pos(ui->Home_digital_clock_1, 23, 96);
    lv_obj_set_size(ui->Home_digital_clock_1, 198, 62);
    lv_label_set_text(ui->Home_digital_clock_1, "11:25:50");
    if (!Home_digital_clock_1_timer_enabled) {
        lv_timer_create(Home_digital_clock_1_timer, 1000, NULL);
        Home_digital_clock_1_timer_enabled = true;
    }

    //Write style for Home_digital_clock_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_radius(ui->Home_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->Home_digital_clock_1, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->Home_digital_clock_1, &lv_font_ZiTiQuanWeiJunHeiW22_50, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->Home_digital_clock_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->Home_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->Home_digital_clock_1, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->Home_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->Home_digital_clock_1, 7, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->Home_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui->Home_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->Home_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->Home_digital_clock_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes Home_spangroup_6
    ui->Home_spangroup_6 = lv_spangroup_create(ui->Home);
    lv_obj_set_pos(ui->Home_spangroup_6, 56, 57);
    lv_obj_set_size(ui->Home_spangroup_6, 134, 19);
    lv_spangroup_set_align(ui->Home_spangroup_6, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->Home_spangroup_6, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->Home_spangroup_6, LV_SPAN_MODE_BREAK);
    //create span
    ui->Home_spangroup_6_span = lv_spangroup_new_span(ui->Home_spangroup_6);
    lv_span_set_text(ui->Home_spangroup_6_span, "2026年10月30日");
    lv_style_set_text_color(lv_span_get_style(ui->Home_spangroup_6_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->Home_spangroup_6_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->Home_spangroup_6_span), &lv_font_ZiTiQuanWeiJunHeiW22_18);

    //Write style state: LV_STATE_DEFAULT for &style_Home_spangroup_6_main_main_default
    static lv_style_t style_Home_spangroup_6_main_main_default;
    ui_init_style(&style_Home_spangroup_6_main_main_default);

    lv_style_set_border_width(&style_Home_spangroup_6_main_main_default, 0);
    lv_style_set_radius(&style_Home_spangroup_6_main_main_default, 0);
    lv_style_set_bg_opa(&style_Home_spangroup_6_main_main_default, 0);
    lv_style_set_pad_top(&style_Home_spangroup_6_main_main_default, 0);
    lv_style_set_pad_right(&style_Home_spangroup_6_main_main_default, 0);
    lv_style_set_pad_bottom(&style_Home_spangroup_6_main_main_default, 0);
    lv_style_set_pad_left(&style_Home_spangroup_6_main_main_default, 0);
    lv_style_set_shadow_width(&style_Home_spangroup_6_main_main_default, 0);
    lv_obj_add_style(ui->Home_spangroup_6, &style_Home_spangroup_6_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->Home_spangroup_6);

    //Write codes Home_spangroup_5
    ui->Home_spangroup_5 = lv_spangroup_create(ui->Home);
    lv_obj_set_pos(ui->Home_spangroup_5, 180, 4);
    lv_obj_set_size(ui->Home_spangroup_5, 56, 21);
    lv_spangroup_set_align(ui->Home_spangroup_5, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->Home_spangroup_5, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->Home_spangroup_5, LV_SPAN_MODE_BREAK);
    //create span
    ui->Home_spangroup_5_span = lv_spangroup_new_span(ui->Home_spangroup_5);
    lv_span_set_text(ui->Home_spangroup_5_span, "星期五");
    lv_style_set_text_color(lv_span_get_style(ui->Home_spangroup_5_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->Home_spangroup_5_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->Home_spangroup_5_span), &lv_font_ZiTiQuanWeiJunHeiW22_18);

    //Write style state: LV_STATE_DEFAULT for &style_Home_spangroup_5_main_main_default
    static lv_style_t style_Home_spangroup_5_main_main_default;
    ui_init_style(&style_Home_spangroup_5_main_main_default);

    lv_style_set_border_width(&style_Home_spangroup_5_main_main_default, 0);
    lv_style_set_radius(&style_Home_spangroup_5_main_main_default, 0);
    lv_style_set_bg_opa(&style_Home_spangroup_5_main_main_default, 0);
    lv_style_set_pad_top(&style_Home_spangroup_5_main_main_default, 0);
    lv_style_set_pad_right(&style_Home_spangroup_5_main_main_default, 0);
    lv_style_set_pad_bottom(&style_Home_spangroup_5_main_main_default, 0);
    lv_style_set_pad_left(&style_Home_spangroup_5_main_main_default, 0);
    lv_style_set_shadow_width(&style_Home_spangroup_5_main_main_default, 0);
    lv_obj_add_style(ui->Home_spangroup_5, &style_Home_spangroup_5_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->Home_spangroup_5);

    //Write codes Home_spangroup_4
    ui->Home_spangroup_4 = lv_spangroup_create(ui->Home);
    lv_obj_set_pos(ui->Home_spangroup_4, 5, 259);
    lv_obj_set_size(ui->Home_spangroup_4, 109, 15);
    lv_spangroup_set_align(ui->Home_spangroup_4, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->Home_spangroup_4, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->Home_spangroup_4, LV_SPAN_MODE_BREAK);
    //create span
    ui->Home_spangroup_4_span = lv_spangroup_new_span(ui->Home_spangroup_4);
    lv_span_set_text(ui->Home_spangroup_4_span, "体表温湿度：\n");
    lv_style_set_text_color(lv_span_get_style(ui->Home_spangroup_4_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->Home_spangroup_4_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->Home_spangroup_4_span), &lv_font_ZiTiQuanWeiJunHeiW22_18);

    //Write style state: LV_STATE_DEFAULT for &style_Home_spangroup_4_main_main_default
    static lv_style_t style_Home_spangroup_4_main_main_default;
    ui_init_style(&style_Home_spangroup_4_main_main_default);

    lv_style_set_border_width(&style_Home_spangroup_4_main_main_default, 0);
    lv_style_set_radius(&style_Home_spangroup_4_main_main_default, 0);
    lv_style_set_bg_opa(&style_Home_spangroup_4_main_main_default, 0);
    lv_style_set_pad_top(&style_Home_spangroup_4_main_main_default, 0);
    lv_style_set_pad_right(&style_Home_spangroup_4_main_main_default, 0);
    lv_style_set_pad_bottom(&style_Home_spangroup_4_main_main_default, 0);
    lv_style_set_pad_left(&style_Home_spangroup_4_main_main_default, 0);
    lv_style_set_shadow_width(&style_Home_spangroup_4_main_main_default, 0);
    lv_obj_add_style(ui->Home_spangroup_4, &style_Home_spangroup_4_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->Home_spangroup_4);

    //Write codes Home_spangroup_3
    ui->Home_spangroup_3 = lv_spangroup_create(ui->Home);
    lv_obj_set_pos(ui->Home_spangroup_3, 118, 259);
    lv_obj_set_size(ui->Home_spangroup_3, 42, 17);
    lv_spangroup_set_align(ui->Home_spangroup_3, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->Home_spangroup_3, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->Home_spangroup_3, LV_SPAN_MODE_BREAK);
    //create span
    ui->Home_spangroup_3_span = lv_spangroup_new_span(ui->Home_spangroup_3);
    lv_span_set_text(ui->Home_spangroup_3_span, "30℃");
    lv_style_set_text_color(lv_span_get_style(ui->Home_spangroup_3_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->Home_spangroup_3_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->Home_spangroup_3_span), &lv_font_ZiTiQuanWeiJunHeiW22_18);

    //Write style state: LV_STATE_DEFAULT for &style_Home_spangroup_3_main_main_default
    static lv_style_t style_Home_spangroup_3_main_main_default;
    ui_init_style(&style_Home_spangroup_3_main_main_default);

    lv_style_set_border_width(&style_Home_spangroup_3_main_main_default, 0);
    lv_style_set_radius(&style_Home_spangroup_3_main_main_default, 0);
    lv_style_set_bg_opa(&style_Home_spangroup_3_main_main_default, 0);
    lv_style_set_pad_top(&style_Home_spangroup_3_main_main_default, 0);
    lv_style_set_pad_right(&style_Home_spangroup_3_main_main_default, 0);
    lv_style_set_pad_bottom(&style_Home_spangroup_3_main_main_default, 0);
    lv_style_set_pad_left(&style_Home_spangroup_3_main_main_default, 0);
    lv_style_set_shadow_width(&style_Home_spangroup_3_main_main_default, 0);
    lv_obj_add_style(ui->Home_spangroup_3, &style_Home_spangroup_3_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->Home_spangroup_3);

    //Write codes Home_spangroup_2
    ui->Home_spangroup_2 = lv_spangroup_create(ui->Home);
    lv_obj_set_pos(ui->Home_spangroup_2, 170, 259);
    lv_obj_set_size(ui->Home_spangroup_2, 46, 18);
    lv_spangroup_set_align(ui->Home_spangroup_2, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->Home_spangroup_2, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->Home_spangroup_2, LV_SPAN_MODE_FIXED);
    //create span
    ui->Home_spangroup_2_span = lv_spangroup_new_span(ui->Home_spangroup_2);
    lv_span_set_text(ui->Home_spangroup_2_span, "70%\n");
    lv_style_set_text_color(lv_span_get_style(ui->Home_spangroup_2_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->Home_spangroup_2_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->Home_spangroup_2_span), &lv_font_ZiTiQuanWeiJunHeiW22_18);

    //Write style state: LV_STATE_DEFAULT for &style_Home_spangroup_2_main_main_default
    static lv_style_t style_Home_spangroup_2_main_main_default;
    ui_init_style(&style_Home_spangroup_2_main_main_default);

    lv_style_set_border_width(&style_Home_spangroup_2_main_main_default, 0);
    lv_style_set_radius(&style_Home_spangroup_2_main_main_default, 0);
    lv_style_set_bg_opa(&style_Home_spangroup_2_main_main_default, 0);
    lv_style_set_pad_top(&style_Home_spangroup_2_main_main_default, 0);
    lv_style_set_pad_right(&style_Home_spangroup_2_main_main_default, 0);
    lv_style_set_pad_bottom(&style_Home_spangroup_2_main_main_default, 0);
    lv_style_set_pad_left(&style_Home_spangroup_2_main_main_default, 0);
    lv_style_set_shadow_width(&style_Home_spangroup_2_main_main_default, 0);
    lv_obj_add_style(ui->Home_spangroup_2, &style_Home_spangroup_2_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->Home_spangroup_2);

    //Write codes Home_img_2
    ui->Home_img_2 = lv_image_create(ui->Home);
    lv_obj_set_pos(ui->Home_img_2, 8, 9);
    lv_obj_set_size(ui->Home_img_2, 35, 30);
    lv_obj_add_flag(ui->Home_img_2, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->Home_img_2, &_wifi_RGB565A8_35x30);
    lv_image_set_pivot(ui->Home_img_2, 50,50);
    lv_image_set_rotation(ui->Home_img_2, 0);

    //Write style for Home_img_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->Home_img_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_recolor(ui->Home_img_2, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->Home_img_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes Home_img_1
    ui->Home_img_1 = lv_image_create(ui->Home);
    lv_obj_set_pos(ui->Home_img_1, 150, 22);
    lv_obj_set_size(ui->Home_img_1, 42, 21);
    lv_obj_add_flag(ui->Home_img_1, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->Home_img_1, &_Battery_RGB565A8_42x21);
    lv_image_set_pivot(ui->Home_img_1, 50,50);
    lv_image_set_rotation(ui->Home_img_1, 0);

    //Write style for Home_img_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->Home_img_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->Home_img_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes Home_spangroup_1
    ui->Home_spangroup_1 = lv_spangroup_create(ui->Home);
    lv_obj_set_pos(ui->Home_spangroup_1, 190, 22);
    lv_obj_set_size(ui->Home_spangroup_1, 47, 18);
    lv_spangroup_set_align(ui->Home_spangroup_1, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->Home_spangroup_1, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->Home_spangroup_1, LV_SPAN_MODE_BREAK);
    //create span
    ui->Home_spangroup_1_span = lv_spangroup_new_span(ui->Home_spangroup_1);
    lv_span_set_text(ui->Home_spangroup_1_span, "100% ");
    lv_style_set_text_color(lv_span_get_style(ui->Home_spangroup_1_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->Home_spangroup_1_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->Home_spangroup_1_span), &lv_font_ZiTiQuanWeiJunHeiW22_18);

    //Write style state: LV_STATE_DEFAULT for &style_Home_spangroup_1_main_main_default
    static lv_style_t style_Home_spangroup_1_main_main_default;
    ui_init_style(&style_Home_spangroup_1_main_main_default);

    lv_style_set_border_width(&style_Home_spangroup_1_main_main_default, 0);
    lv_style_set_radius(&style_Home_spangroup_1_main_main_default, 0);
    lv_style_set_bg_opa(&style_Home_spangroup_1_main_main_default, 0);
    lv_style_set_pad_top(&style_Home_spangroup_1_main_main_default, 0);
    lv_style_set_pad_right(&style_Home_spangroup_1_main_main_default, 0);
    lv_style_set_pad_bottom(&style_Home_spangroup_1_main_main_default, 0);
    lv_style_set_pad_left(&style_Home_spangroup_1_main_main_default, 0);
    lv_style_set_shadow_width(&style_Home_spangroup_1_main_main_default, 0);
    lv_obj_add_style(ui->Home_spangroup_1, &style_Home_spangroup_1_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->Home_spangroup_1);

    //The custom code of Home.


    //Update current screen layout.
    lv_obj_update_layout(ui->Home);

    //Init events for screen.
    events_init_Home(ui);
}
