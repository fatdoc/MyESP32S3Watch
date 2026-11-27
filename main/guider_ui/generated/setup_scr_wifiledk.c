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



void setup_scr_wifiledk(lv_ui *ui)
{
    //Write codes wifiledk
    ui->wifiledk = lv_obj_create(NULL);
    lv_obj_set_size(ui->wifiledk, 240, 280);
    lv_obj_set_scrollbar_mode(ui->wifiledk, LV_SCROLLBAR_MODE_OFF);

    //Write style for wifiledk, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->wifiledk, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->wifiledk, lv_color_hex(0x60adf3), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->wifiledk, LV_GRAD_DIR_VER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_color(ui->wifiledk, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_main_stop(ui->wifiledk, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_stop(ui->wifiledk, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes wifiledk_img_1
    ui->wifiledk_img_1 = lv_image_create(ui->wifiledk);
    lv_obj_set_pos(ui->wifiledk_img_1, 87, 6);
    lv_obj_set_size(ui->wifiledk_img_1, 78, 79);
    lv_obj_add_flag(ui->wifiledk_img_1, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->wifiledk_img_1, &_wifi_RGB565A8_78x79);
    lv_image_set_pivot(ui->wifiledk_img_1, 50,50);
    lv_image_set_rotation(ui->wifiledk_img_1, 0);

    //Write style for wifiledk_img_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->wifiledk_img_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->wifiledk_img_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes wifiledk_sw_1
    ui->wifiledk_sw_1 = lv_switch_create(ui->wifiledk);
    lv_obj_set_pos(ui->wifiledk_sw_1, 165, 39);
    lv_obj_set_size(ui->wifiledk_sw_1, 44, 20);

    //Write style for wifiledk_sw_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->wifiledk_sw_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->wifiledk_sw_1, lv_color_hex(0xe6e2e6), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->wifiledk_sw_1, LV_GRAD_DIR_NONE, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->wifiledk_sw_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->wifiledk_sw_1, 10, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->wifiledk_sw_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for wifiledk_sw_1, Part: LV_PART_INDICATOR, State: LV_STATE_CHECKED.
    lv_obj_set_style_bg_opa(ui->wifiledk_sw_1, 255, LV_PART_INDICATOR|LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(ui->wifiledk_sw_1, lv_color_hex(0x2195f6), LV_PART_INDICATOR|LV_STATE_CHECKED);
    lv_obj_set_style_bg_grad_dir(ui->wifiledk_sw_1, LV_GRAD_DIR_NONE, LV_PART_INDICATOR|LV_STATE_CHECKED);
    lv_obj_set_style_border_width(ui->wifiledk_sw_1, 0, LV_PART_INDICATOR|LV_STATE_CHECKED);

    //Write style for wifiledk_sw_1, Part: LV_PART_KNOB, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->wifiledk_sw_1, 255, LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->wifiledk_sw_1, lv_color_hex(0xffffff), LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->wifiledk_sw_1, LV_GRAD_DIR_NONE, LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->wifiledk_sw_1, 0, LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->wifiledk_sw_1, 10, LV_PART_KNOB|LV_STATE_DEFAULT);

    //Write codes wifiledk_spangroup_1
    ui->wifiledk_spangroup_1 = lv_spangroup_create(ui->wifiledk);
    lv_obj_set_pos(ui->wifiledk_spangroup_1, 28, 33);
    lv_obj_set_size(ui->wifiledk_spangroup_1, 56, 27);
    lv_spangroup_set_align(ui->wifiledk_spangroup_1, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->wifiledk_spangroup_1, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->wifiledk_spangroup_1, LV_SPAN_MODE_BREAK);
    //create span
    ui->wifiledk_spangroup_1_span = lv_spangroup_new_span(ui->wifiledk_spangroup_1);
    lv_span_set_text(ui->wifiledk_spangroup_1_span, "WiFI");
    lv_style_set_text_color(lv_span_get_style(ui->wifiledk_spangroup_1_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->wifiledk_spangroup_1_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->wifiledk_spangroup_1_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_wifiledk_spangroup_1_main_main_default
    static lv_style_t style_wifiledk_spangroup_1_main_main_default;
    ui_init_style(&style_wifiledk_spangroup_1_main_main_default);

    lv_style_set_border_width(&style_wifiledk_spangroup_1_main_main_default, 0);
    lv_style_set_radius(&style_wifiledk_spangroup_1_main_main_default, 0);
    lv_style_set_bg_opa(&style_wifiledk_spangroup_1_main_main_default, 0);
    lv_style_set_pad_top(&style_wifiledk_spangroup_1_main_main_default, 0);
    lv_style_set_pad_right(&style_wifiledk_spangroup_1_main_main_default, 0);
    lv_style_set_pad_bottom(&style_wifiledk_spangroup_1_main_main_default, 0);
    lv_style_set_pad_left(&style_wifiledk_spangroup_1_main_main_default, 0);
    lv_style_set_shadow_width(&style_wifiledk_spangroup_1_main_main_default, 0);
    lv_obj_add_style(ui->wifiledk_spangroup_1, &style_wifiledk_spangroup_1_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->wifiledk_spangroup_1);

    //Write codes wifiledk_slider_1
    ui->wifiledk_slider_1 = lv_slider_create(ui->wifiledk);
    lv_obj_set_pos(ui->wifiledk_slider_1, 29, 189);
    lv_obj_set_size(ui->wifiledk_slider_1, 193, 16);
    lv_slider_set_range(ui->wifiledk_slider_1, 0, 100);
    lv_slider_set_mode(ui->wifiledk_slider_1, LV_SLIDER_MODE_NORMAL);
    lv_slider_set_value(ui->wifiledk_slider_1, 50, LV_ANIM_OFF);

    //Write style for wifiledk_slider_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->wifiledk_slider_1, 60, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->wifiledk_slider_1, lv_color_hex(0x2195f6), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->wifiledk_slider_1, LV_GRAD_DIR_NONE, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->wifiledk_slider_1, 8, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_outline_width(ui->wifiledk_slider_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->wifiledk_slider_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for wifiledk_slider_1, Part: LV_PART_INDICATOR, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->wifiledk_slider_1, 255, LV_PART_INDICATOR|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->wifiledk_slider_1, lv_color_hex(0x2195f6), LV_PART_INDICATOR|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->wifiledk_slider_1, LV_GRAD_DIR_NONE, LV_PART_INDICATOR|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->wifiledk_slider_1, 8, LV_PART_INDICATOR|LV_STATE_DEFAULT);

    //Write style for wifiledk_slider_1, Part: LV_PART_KNOB, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->wifiledk_slider_1, 255, LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->wifiledk_slider_1, lv_color_hex(0x2195f6), LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->wifiledk_slider_1, LV_GRAD_DIR_NONE, LV_PART_KNOB|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->wifiledk_slider_1, 8, LV_PART_KNOB|LV_STATE_DEFAULT);

    //Write codes wifiledk_label_1
    ui->wifiledk_label_1 = lv_label_create(ui->wifiledk);
    lv_obj_set_pos(ui->wifiledk_label_1, 76, 133);
    lv_obj_set_size(ui->wifiledk_label_1, 100, 32);
    lv_label_set_text(ui->wifiledk_label_1, "亮度");
    lv_label_set_long_mode(ui->wifiledk_label_1, LV_LABEL_LONG_WRAP);

    //Write style for wifiledk_label_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_border_width(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->wifiledk_label_1, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->wifiledk_label_1, &lv_font_ZiTiQuanWeiJunHeiW22_24, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->wifiledk_label_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_line_space(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->wifiledk_label_1, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->wifiledk_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //The custom code of wifiledk.


    //Update current screen layout.
    lv_obj_update_layout(ui->wifiledk);

    //Init events for screen.
    events_init_wifiledk(ui);
}
