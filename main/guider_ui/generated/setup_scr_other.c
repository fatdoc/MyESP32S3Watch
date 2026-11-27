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



void setup_scr_other(lv_ui *ui)
{
    //Write codes other
    ui->other = lv_obj_create(NULL);
    lv_obj_set_size(ui->other, 240, 280);
    lv_obj_set_scrollbar_mode(ui->other, LV_SCROLLBAR_MODE_OFF);

    //Write style for other, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->other, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->other, lv_color_hex(0xaccfd2), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->other, LV_GRAD_DIR_HOR, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_color(ui->other, lv_color_hex(0x98c8f1), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_main_stop(ui->other, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_stop(ui->other, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes other_spangroup_1
    ui->other_spangroup_1 = lv_spangroup_create(ui->other);
    lv_obj_set_pos(ui->other_spangroup_1, 70, 37);
    lv_obj_set_size(ui->other_spangroup_1, 149, 28);
    lv_spangroup_set_align(ui->other_spangroup_1, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->other_spangroup_1, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->other_spangroup_1, LV_SPAN_MODE_BREAK);
    //create span
    ui->other_spangroup_1_span = lv_spangroup_new_span(ui->other_spangroup_1);
    lv_span_set_text(ui->other_spangroup_1_span, "患者身体指标");
    lv_style_set_text_color(lv_span_get_style(ui->other_spangroup_1_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->other_spangroup_1_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->other_spangroup_1_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_other_spangroup_1_main_main_default
    static lv_style_t style_other_spangroup_1_main_main_default;
    ui_init_style(&style_other_spangroup_1_main_main_default);

    lv_style_set_border_width(&style_other_spangroup_1_main_main_default, 0);
    lv_style_set_radius(&style_other_spangroup_1_main_main_default, 0);
    lv_style_set_bg_opa(&style_other_spangroup_1_main_main_default, 0);
    lv_style_set_pad_top(&style_other_spangroup_1_main_main_default, 0);
    lv_style_set_pad_right(&style_other_spangroup_1_main_main_default, 0);
    lv_style_set_pad_bottom(&style_other_spangroup_1_main_main_default, 0);
    lv_style_set_pad_left(&style_other_spangroup_1_main_main_default, 0);
    lv_style_set_shadow_width(&style_other_spangroup_1_main_main_default, 0);
    lv_obj_add_style(ui->other_spangroup_1, &style_other_spangroup_1_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->other_spangroup_1);

    //Write codes other_img_1
    ui->other_img_1 = lv_image_create(ui->other);
    lv_obj_set_pos(ui->other_img_1, 11, 13);
    lv_obj_set_size(ui->other_img_1, 59, 62);
    lv_obj_add_flag(ui->other_img_1, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->other_img_1, &_zhibiao_RGB565A8_59x62);
    lv_image_set_pivot(ui->other_img_1, 50,50);
    lv_image_set_rotation(ui->other_img_1, 0);

    //Write style for other_img_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->other_img_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->other_img_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes other_img_2
    ui->other_img_2 = lv_image_create(ui->other);
    lv_obj_set_pos(ui->other_img_2, 8, 86);
    lv_obj_set_size(ui->other_img_2, 46, 45);
    lv_obj_add_flag(ui->other_img_2, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->other_img_2, &_xueya_RGB565A8_46x45);
    lv_image_set_pivot(ui->other_img_2, 50,50);
    lv_image_set_rotation(ui->other_img_2, 0);

    //Write style for other_img_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->other_img_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->other_img_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes other_img_3
    ui->other_img_3 = lv_image_create(ui->other);
    lv_obj_set_pos(ui->other_img_3, 3, 143);
    lv_obj_set_size(ui->other_img_3, 57, 49);
    lv_obj_add_flag(ui->other_img_3, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->other_img_3, &_tan_RGB565A8_57x49);
    lv_image_set_pivot(ui->other_img_3, 50,50);
    lv_image_set_rotation(ui->other_img_3, 0);

    //Write style for other_img_3, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->other_img_3, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_recolor(ui->other_img_3, lv_color_hex(0xf58ba3), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->other_img_3, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes other_spangroup_2
    ui->other_spangroup_2 = lv_spangroup_create(ui->other);
    lv_obj_set_pos(ui->other_spangroup_2, 61, 99);
    lv_obj_set_size(ui->other_spangroup_2, 38, 20);
    lv_spangroup_set_align(ui->other_spangroup_2, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->other_spangroup_2, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->other_spangroup_2, LV_SPAN_MODE_BREAK);
    //create span
    ui->other_spangroup_2_span = lv_spangroup_new_span(ui->other_spangroup_2);
    lv_span_set_text(ui->other_spangroup_2_span, "血压");
    lv_style_set_text_color(lv_span_get_style(ui->other_spangroup_2_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->other_spangroup_2_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->other_spangroup_2_span), &lv_font_ZiTiQuanWeiJunHeiW22_18);

    //Write style state: LV_STATE_DEFAULT for &style_other_spangroup_2_main_main_default
    static lv_style_t style_other_spangroup_2_main_main_default;
    ui_init_style(&style_other_spangroup_2_main_main_default);

    lv_style_set_border_width(&style_other_spangroup_2_main_main_default, 0);
    lv_style_set_radius(&style_other_spangroup_2_main_main_default, 0);
    lv_style_set_bg_opa(&style_other_spangroup_2_main_main_default, 0);
    lv_style_set_pad_top(&style_other_spangroup_2_main_main_default, 0);
    lv_style_set_pad_right(&style_other_spangroup_2_main_main_default, 0);
    lv_style_set_pad_bottom(&style_other_spangroup_2_main_main_default, 0);
    lv_style_set_pad_left(&style_other_spangroup_2_main_main_default, 0);
    lv_style_set_shadow_width(&style_other_spangroup_2_main_main_default, 0);
    lv_obj_add_style(ui->other_spangroup_2, &style_other_spangroup_2_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->other_spangroup_2);

    //Write codes other_spangroup_3
    ui->other_spangroup_3 = lv_spangroup_create(ui->other);
    lv_obj_set_pos(ui->other_spangroup_3, 60, 161);
    lv_obj_set_size(ui->other_spangroup_3, 40, 15);
    lv_spangroup_set_align(ui->other_spangroup_3, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->other_spangroup_3, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->other_spangroup_3, LV_SPAN_MODE_BREAK);
    //create span
    ui->other_spangroup_3_span = lv_spangroup_new_span(ui->other_spangroup_3);
    lv_span_set_text(ui->other_spangroup_3_span, "血糖");
    lv_style_set_text_color(lv_span_get_style(ui->other_spangroup_3_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->other_spangroup_3_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->other_spangroup_3_span), &lv_font_ZiTiQuanWeiJunHeiW22_18);

    //Write style state: LV_STATE_DEFAULT for &style_other_spangroup_3_main_main_default
    static lv_style_t style_other_spangroup_3_main_main_default;
    ui_init_style(&style_other_spangroup_3_main_main_default);

    lv_style_set_border_width(&style_other_spangroup_3_main_main_default, 0);
    lv_style_set_radius(&style_other_spangroup_3_main_main_default, 0);
    lv_style_set_bg_opa(&style_other_spangroup_3_main_main_default, 0);
    lv_style_set_pad_top(&style_other_spangroup_3_main_main_default, 0);
    lv_style_set_pad_right(&style_other_spangroup_3_main_main_default, 0);
    lv_style_set_pad_bottom(&style_other_spangroup_3_main_main_default, 0);
    lv_style_set_pad_left(&style_other_spangroup_3_main_main_default, 0);
    lv_style_set_shadow_width(&style_other_spangroup_3_main_main_default, 0);
    lv_obj_add_style(ui->other_spangroup_3, &style_other_spangroup_3_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->other_spangroup_3);

    //Write codes other_ta_1
    ui->other_ta_1 = lv_textarea_create(ui->other);
    lv_obj_set_pos(ui->other_ta_1, 106, 95);
    lv_obj_set_size(ui->other_ta_1, 64, 28);
    lv_textarea_set_text(ui->other_ta_1, "140");
    lv_textarea_set_placeholder_text(ui->other_ta_1, "");
    lv_textarea_set_password_bullet(ui->other_ta_1, "*");
    lv_textarea_set_password_mode(ui->other_ta_1, false);
    lv_textarea_set_one_line(ui->other_ta_1, false);
    lv_textarea_set_accepted_chars(ui->other_ta_1, "");
    lv_textarea_set_max_length(ui->other_ta_1, 32);
#if LV_USE_KEYBOARD
    lv_obj_add_event_cb(ui->other_ta_1, ta_event_cb, LV_EVENT_ALL, ui->g_kb_top_layer);
#endif

    //Write style for other_ta_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_text_color(ui->other_ta_1, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->other_ta_1, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->other_ta_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->other_ta_1, 2, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->other_ta_1, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->other_ta_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->other_ta_1, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->other_ta_1, LV_GRAD_DIR_NONE, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->other_ta_1, 2, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(ui->other_ta_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(ui->other_ta_1, lv_color_hex(0xe6e6e6), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_side(ui->other_ta_1, LV_BORDER_SIDE_FULL, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->other_ta_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->other_ta_1, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->other_ta_1, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->other_ta_1, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->other_ta_1, 4, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for other_ta_1, Part: LV_PART_SCROLLBAR, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->other_ta_1, 255, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->other_ta_1, lv_color_hex(0x2195f6), LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->other_ta_1, LV_GRAD_DIR_NONE, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->other_ta_1, 0, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);

    //Write codes other_ta_2
    ui->other_ta_2 = lv_textarea_create(ui->other);
    lv_obj_set_pos(ui->other_ta_2, 107, 154);
    lv_obj_set_size(ui->other_ta_2, 63, 28);
    lv_textarea_set_text(ui->other_ta_2, "5.2");
    lv_textarea_set_placeholder_text(ui->other_ta_2, "");
    lv_textarea_set_password_bullet(ui->other_ta_2, "*");
    lv_textarea_set_password_mode(ui->other_ta_2, false);
    lv_textarea_set_one_line(ui->other_ta_2, false);
    lv_textarea_set_accepted_chars(ui->other_ta_2, "");
    lv_textarea_set_max_length(ui->other_ta_2, 32);
#if LV_USE_KEYBOARD
    lv_obj_add_event_cb(ui->other_ta_2, ta_event_cb, LV_EVENT_ALL, ui->g_kb_top_layer);
#endif

    //Write style for other_ta_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_text_color(ui->other_ta_2, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->other_ta_2, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->other_ta_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->other_ta_2, 2, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->other_ta_2, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->other_ta_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->other_ta_2, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->other_ta_2, LV_GRAD_DIR_NONE, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->other_ta_2, 2, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(ui->other_ta_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(ui->other_ta_2, lv_color_hex(0xe6e6e6), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_side(ui->other_ta_2, LV_BORDER_SIDE_FULL, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->other_ta_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->other_ta_2, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->other_ta_2, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->other_ta_2, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->other_ta_2, 4, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for other_ta_2, Part: LV_PART_SCROLLBAR, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->other_ta_2, 255, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->other_ta_2, lv_color_hex(0x2195f6), LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->other_ta_2, LV_GRAD_DIR_NONE, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->other_ta_2, 0, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);

    //Write codes other_label_1
    ui->other_label_1 = lv_label_create(ui->other);
    lv_obj_set_pos(ui->other_label_1, 174, 99);
    lv_obj_set_size(ui->other_label_1, 60, 20);
    lv_label_set_text(ui->other_label_1, "mmHg");
    lv_label_set_long_mode(ui->other_label_1, LV_LABEL_LONG_WRAP);

    //Write style for other_label_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_border_width(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->other_label_1, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->other_label_1, &lv_font_ZiTiQuanWeiJunHeiW22_16, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->other_label_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_line_space(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->other_label_1, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->other_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes other_label_2
    ui->other_label_2 = lv_label_create(ui->other);
    lv_obj_set_pos(ui->other_label_2, 174, 161);
    lv_obj_set_size(ui->other_label_2, 60, 20);
    lv_label_set_text(ui->other_label_2, "mmol/L");
    lv_label_set_long_mode(ui->other_label_2, LV_LABEL_LONG_WRAP);

    //Write style for other_label_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_border_width(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->other_label_2, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->other_label_2, &lv_font_ZiTiQuanWeiJunHeiW22_16, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->other_label_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_line_space(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->other_label_2, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->other_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //The custom code of other.


    //Update current screen layout.
    lv_obj_update_layout(ui->other);

    //Init events for screen.
    events_init_other(ui);
}
