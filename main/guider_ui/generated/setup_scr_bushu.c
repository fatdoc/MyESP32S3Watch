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



void setup_scr_bushu(lv_ui *ui)
{
    //Write codes bushu
    ui->bushu = lv_obj_create(NULL);
    lv_obj_set_size(ui->bushu, 240, 280);
    lv_obj_set_scrollbar_mode(ui->bushu, LV_SCROLLBAR_MODE_OFF);

    //Write style for bushu, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->bushu, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    /* sim 补丁：导出写的是外部文件路径，模拟器里没有，改为内嵌图片资源 */
    lv_obj_set_style_bg_image_src(ui->bushu, &_80cff2e0f481caf9d6304e5893d30f6a_RGB565A8_240x280, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_opa(ui->bushu, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_recolor_opa(ui->bushu, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes bushu_ta_1
    ui->bushu_ta_1 = lv_textarea_create(ui->bushu);
    lv_obj_set_pos(ui->bushu_ta_1, 117, 47);
    lv_obj_set_size(ui->bushu_ta_1, 74, 36);
    lv_textarea_set_text(ui->bushu_ta_1, "10000");
    lv_textarea_set_placeholder_text(ui->bushu_ta_1, "");
    lv_textarea_set_password_bullet(ui->bushu_ta_1, "*");
    lv_textarea_set_password_mode(ui->bushu_ta_1, false);
    lv_textarea_set_one_line(ui->bushu_ta_1, true);
    lv_textarea_set_accepted_chars(ui->bushu_ta_1, "");
    lv_textarea_set_max_length(ui->bushu_ta_1, 5);
#if LV_USE_KEYBOARD
    lv_obj_add_event_cb(ui->bushu_ta_1, ta_event_cb, LV_EVENT_ALL, ui->g_kb_top_layer);
#endif

    //Write style for bushu_ta_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_text_color(ui->bushu_ta_1, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->bushu_ta_1, &lv_font_ZiTiQuanWeiJunHeiW22_18, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->bushu_ta_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->bushu_ta_1, 2, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->bushu_ta_1, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->bushu_ta_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->bushu_ta_1, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->bushu_ta_1, LV_GRAD_DIR_NONE, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->bushu_ta_1, 2, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(ui->bushu_ta_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(ui->bushu_ta_1, lv_color_hex(0xe6e6e6), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_side(ui->bushu_ta_1, LV_BORDER_SIDE_FULL, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->bushu_ta_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->bushu_ta_1, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->bushu_ta_1, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->bushu_ta_1, 4, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->bushu_ta_1, 4, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for bushu_ta_1, Part: LV_PART_SCROLLBAR, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->bushu_ta_1, 255, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->bushu_ta_1, lv_color_hex(0x2195f6), LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->bushu_ta_1, LV_GRAD_DIR_NONE, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->bushu_ta_1, 0, LV_PART_SCROLLBAR|LV_STATE_DEFAULT);

    //Write codes bushu_spangroup_2
    ui->bushu_spangroup_2 = lv_spangroup_create(ui->bushu);
    lv_obj_set_pos(ui->bushu_spangroup_2, 3, 50);
    lv_obj_set_size(ui->bushu_spangroup_2, 121, 28);
    lv_spangroup_set_align(ui->bushu_spangroup_2, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->bushu_spangroup_2, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->bushu_spangroup_2, LV_SPAN_MODE_BREAK);
    //create span
    ui->bushu_spangroup_2_span = lv_spangroup_new_span(ui->bushu_spangroup_2);
    lv_span_set_text(ui->bushu_spangroup_2_span, "目标步数：\n\n");
    lv_style_set_text_color(lv_span_get_style(ui->bushu_spangroup_2_span), lv_color_hex(0xffffff));
    lv_style_set_text_decor(lv_span_get_style(ui->bushu_spangroup_2_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->bushu_spangroup_2_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_bushu_spangroup_2_main_main_default
    static lv_style_t style_bushu_spangroup_2_main_main_default;
    ui_init_style(&style_bushu_spangroup_2_main_main_default);

    lv_style_set_border_width(&style_bushu_spangroup_2_main_main_default, 0);
    lv_style_set_radius(&style_bushu_spangroup_2_main_main_default, 0);
    lv_style_set_bg_opa(&style_bushu_spangroup_2_main_main_default, 0);
    lv_style_set_pad_top(&style_bushu_spangroup_2_main_main_default, 0);
    lv_style_set_pad_right(&style_bushu_spangroup_2_main_main_default, 0);
    lv_style_set_pad_bottom(&style_bushu_spangroup_2_main_main_default, 0);
    lv_style_set_pad_left(&style_bushu_spangroup_2_main_main_default, 0);
    lv_style_set_shadow_width(&style_bushu_spangroup_2_main_main_default, 0);
    lv_obj_add_style(ui->bushu_spangroup_2, &style_bushu_spangroup_2_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->bushu_spangroup_2);

    //Write codes bushu_spangroup_1
    ui->bushu_spangroup_1 = lv_spangroup_create(ui->bushu);
    lv_obj_set_pos(ui->bushu_spangroup_1, 96, 11);
    lv_obj_set_size(ui->bushu_spangroup_1, 51, 30);
    lv_spangroup_set_align(ui->bushu_spangroup_1, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->bushu_spangroup_1, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->bushu_spangroup_1, LV_SPAN_MODE_BREAK);
    //create span
    ui->bushu_spangroup_1_span = lv_spangroup_new_span(ui->bushu_spangroup_1);
    lv_span_set_text(ui->bushu_spangroup_1_span, "步数\n");
    lv_style_set_text_color(lv_span_get_style(ui->bushu_spangroup_1_span), lv_color_hex(0xffffff));
    lv_style_set_text_decor(lv_span_get_style(ui->bushu_spangroup_1_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->bushu_spangroup_1_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_bushu_spangroup_1_main_main_default
    static lv_style_t style_bushu_spangroup_1_main_main_default;
    ui_init_style(&style_bushu_spangroup_1_main_main_default);

    lv_style_set_border_width(&style_bushu_spangroup_1_main_main_default, 0);
    lv_style_set_radius(&style_bushu_spangroup_1_main_main_default, 0);
    lv_style_set_bg_opa(&style_bushu_spangroup_1_main_main_default, 0);
    lv_style_set_pad_top(&style_bushu_spangroup_1_main_main_default, 0);
    lv_style_set_pad_right(&style_bushu_spangroup_1_main_main_default, 0);
    lv_style_set_pad_bottom(&style_bushu_spangroup_1_main_main_default, 0);
    lv_style_set_pad_left(&style_bushu_spangroup_1_main_main_default, 0);
    lv_style_set_shadow_width(&style_bushu_spangroup_1_main_main_default, 0);
    lv_obj_add_style(ui->bushu_spangroup_1, &style_bushu_spangroup_1_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->bushu_spangroup_1);

    //Write codes bushu_spangroup_3
    ui->bushu_spangroup_3 = lv_spangroup_create(ui->bushu);
    lv_obj_set_pos(ui->bushu_spangroup_3, 59, 190);
    lv_obj_set_size(ui->bushu_spangroup_3, 110, 50);
    lv_spangroup_set_align(ui->bushu_spangroup_3, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->bushu_spangroup_3, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->bushu_spangroup_3, LV_SPAN_MODE_BREAK);
    //create span
    ui->bushu_spangroup_3_span = lv_spangroup_new_span(ui->bushu_spangroup_3);
    lv_span_set_text(ui->bushu_spangroup_3_span, "1000\n");
    lv_style_set_text_color(lv_span_get_style(ui->bushu_spangroup_3_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->bushu_spangroup_3_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->bushu_spangroup_3_span), &lv_font_ZiTiQuanWeiJunHeiW22_50);

    //Write style state: LV_STATE_DEFAULT for &style_bushu_spangroup_3_main_main_default
    static lv_style_t style_bushu_spangroup_3_main_main_default;
    ui_init_style(&style_bushu_spangroup_3_main_main_default);

    lv_style_set_border_width(&style_bushu_spangroup_3_main_main_default, 0);
    lv_style_set_radius(&style_bushu_spangroup_3_main_main_default, 0);
    lv_style_set_bg_opa(&style_bushu_spangroup_3_main_main_default, 0);
    lv_style_set_pad_top(&style_bushu_spangroup_3_main_main_default, 0);
    lv_style_set_pad_right(&style_bushu_spangroup_3_main_main_default, 0);
    lv_style_set_pad_bottom(&style_bushu_spangroup_3_main_main_default, 0);
    lv_style_set_pad_left(&style_bushu_spangroup_3_main_main_default, 0);
    lv_style_set_shadow_width(&style_bushu_spangroup_3_main_main_default, 0);
    lv_obj_add_style(ui->bushu_spangroup_3, &style_bushu_spangroup_3_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->bushu_spangroup_3);

    //Write codes bushu_arc_1
    ui->bushu_arc_1 = lv_arc_create(ui->bushu);
    lv_obj_set_pos(ui->bushu_arc_1, 70, 93);
    lv_obj_set_size(ui->bushu_arc_1, 87, 92);
    lv_arc_set_mode(ui->bushu_arc_1, LV_ARC_MODE_NORMAL);
    lv_arc_set_range(ui->bushu_arc_1, 0, 100);
    lv_arc_set_bg_angles(ui->bushu_arc_1, 135, 45);
    lv_arc_set_value(ui->bushu_arc_1, 70);
    lv_arc_set_rotation(ui->bushu_arc_1, 0);

    //Write style for bushu_arc_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->bushu_arc_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->bushu_arc_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_arc_width(ui->bushu_arc_1, 12, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_arc_opa(ui->bushu_arc_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_arc_color(ui->bushu_arc_1, lv_color_hex(0xe6e6e6), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_arc_rounded(ui->bushu_arc_1, true, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->bushu_arc_1, 6, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->bushu_arc_1, 20, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui->bushu_arc_1, 20, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->bushu_arc_1, 20, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->bushu_arc_1, 20, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->bushu_arc_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for bushu_arc_1, Part: LV_PART_INDICATOR, State: LV_STATE_DEFAULT.
    lv_obj_set_style_arc_width(ui->bushu_arc_1, 12, LV_PART_INDICATOR|LV_STATE_DEFAULT);
    lv_obj_set_style_arc_opa(ui->bushu_arc_1, 255, LV_PART_INDICATOR|LV_STATE_DEFAULT);
    lv_obj_set_style_arc_color(ui->bushu_arc_1, lv_color_hex(0x2195f6), LV_PART_INDICATOR|LV_STATE_DEFAULT);
    lv_obj_set_style_arc_rounded(ui->bushu_arc_1, true, LV_PART_INDICATOR|LV_STATE_DEFAULT);

    //Write style for bushu_arc_1, Part: LV_PART_KNOB, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->bushu_arc_1, 255, LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->bushu_arc_1, lv_color_hex(0x2195f6), LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->bushu_arc_1, LV_GRAD_DIR_NONE, LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(ui->bushu_arc_1, 5, LV_PART_KNOB|LV_STATE_DEFAULT);

    //The custom code of bushu.


    //Update current screen layout.
    lv_obj_update_layout(ui->bushu);

    //Init events for screen.
    events_init_bushu(ui);
}
