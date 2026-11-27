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



void setup_scr_shezhi(lv_ui *ui)
{
    //Write codes shezhi
    ui->shezhi = lv_obj_create(NULL);
    lv_obj_set_size(ui->shezhi, 240, 280);
    lv_obj_set_scrollbar_mode(ui->shezhi, LV_SCROLLBAR_MODE_OFF);

    //Write style for shezhi, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->shezhi, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->shezhi, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->shezhi, LV_GRAD_DIR_HOR, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_color(ui->shezhi, lv_color_hex(0x56a8d8), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_main_stop(ui->shezhi, 20, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_stop(ui->shezhi, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes shezhi_img_1
    ui->shezhi_img_1 = lv_image_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_img_1, 26, 11);
    lv_obj_set_size(ui->shezhi_img_1, 59, 51);
    lv_obj_add_flag(ui->shezhi_img_1, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->shezhi_img_1, &_alarm_RGB565A8_59x51);
    lv_image_set_pivot(ui->shezhi_img_1, 50,50);
    lv_image_set_rotation(ui->shezhi_img_1, 0);

    //Write style for shezhi_img_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_img_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->shezhi_img_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes shezhi_spangroup_2
    ui->shezhi_spangroup_2 = lv_spangroup_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_spangroup_2, 96, 34);
    lv_obj_set_size(ui->shezhi_spangroup_2, 97, 26);
    lv_spangroup_set_align(ui->shezhi_spangroup_2, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->shezhi_spangroup_2, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->shezhi_spangroup_2, LV_SPAN_MODE_BREAK);
    //create span
    ui->shezhi_spangroup_2_span = lv_spangroup_new_span(ui->shezhi_spangroup_2);
    lv_span_set_text(ui->shezhi_spangroup_2_span, "预警设置");
    lv_style_set_text_color(lv_span_get_style(ui->shezhi_spangroup_2_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->shezhi_spangroup_2_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->shezhi_spangroup_2_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_shezhi_spangroup_2_main_main_default
    static lv_style_t style_shezhi_spangroup_2_main_main_default;
    ui_init_style(&style_shezhi_spangroup_2_main_main_default);

    lv_style_set_border_width(&style_shezhi_spangroup_2_main_main_default, 0);
    lv_style_set_radius(&style_shezhi_spangroup_2_main_main_default, 0);
    lv_style_set_bg_opa(&style_shezhi_spangroup_2_main_main_default, 0);
    lv_style_set_pad_top(&style_shezhi_spangroup_2_main_main_default, 0);
    lv_style_set_pad_right(&style_shezhi_spangroup_2_main_main_default, 0);
    lv_style_set_pad_bottom(&style_shezhi_spangroup_2_main_main_default, 0);
    lv_style_set_pad_left(&style_shezhi_spangroup_2_main_main_default, 0);
    lv_style_set_shadow_width(&style_shezhi_spangroup_2_main_main_default, 0);
    lv_obj_add_style(ui->shezhi_spangroup_2, &style_shezhi_spangroup_2_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->shezhi_spangroup_2);

    //Write codes shezhi_imgbtn_1
    ui->shezhi_imgbtn_1 = lv_imagebutton_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_imgbtn_1, 4, 80);
    lv_obj_set_size(ui->shezhi_imgbtn_1, 56, 43);
    lv_obj_add_flag(ui->shezhi_imgbtn_1, LV_OBJ_FLAG_CHECKABLE);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_1, LV_IMAGEBUTTON_STATE_RELEASED, &_a6c4595c9d52bfb5f5f37fbec1ece6b6_RGB565A8_56x43, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_1, LV_IMAGEBUTTON_STATE_PRESSED, &_a6c4595c9d52bfb5f5f37fbec1ece6b6_RGB565A8_56x43, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_1, LV_IMAGEBUTTON_STATE_CHECKED_RELEASED, &_a6c4595c9d52bfb5f5f37fbec1ece6b6_RGB565A8_56x43, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_1, LV_IMAGEBUTTON_STATE_CHECKED_PRESSED, &_a6c4595c9d52bfb5f5f37fbec1ece6b6_RGB565A8_56x43, NULL, NULL);
    ui->shezhi_imgbtn_1_label = lv_label_create(ui->shezhi_imgbtn_1);
    lv_label_set_text(ui->shezhi_imgbtn_1_label, "");
    lv_label_set_long_mode(ui->shezhi_imgbtn_1_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(ui->shezhi_imgbtn_1_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(ui->shezhi_imgbtn_1, 0, LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_1, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_1, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->shezhi_imgbtn_1, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_1, Part: LV_PART_MAIN, State: LV_STATE_PRESSED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_1, 0, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_1, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_1, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_1, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_1, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_1, 0, LV_PART_MAIN|LV_STATE_PRESSED);

    //Write style for shezhi_imgbtn_1, Part: LV_PART_MAIN, State: LV_STATE_CHECKED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_1, 0, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_1, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_1, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_1, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_1, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_1, 0, LV_PART_MAIN|LV_STATE_CHECKED);

    //Write style for shezhi_imgbtn_1, Part: LV_PART_MAIN, State: LV_IMAGEBUTTON_STATE_RELEASED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_1, 0, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_1, 255, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);

    //Write codes shezhi_imgbtn_2
    ui->shezhi_imgbtn_2 = lv_imagebutton_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_imgbtn_2, 112, 80);
    lv_obj_set_size(ui->shezhi_imgbtn_2, 69, 52);
    lv_obj_add_flag(ui->shezhi_imgbtn_2, LV_OBJ_FLAG_CHECKABLE);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_2, LV_IMAGEBUTTON_STATE_RELEASED, &_xinlv_RGB565A8_69x52, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_2, LV_IMAGEBUTTON_STATE_PRESSED, &_xinlv_RGB565A8_69x52, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_2, LV_IMAGEBUTTON_STATE_CHECKED_RELEASED, &_xinlv_RGB565A8_69x52, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_2, LV_IMAGEBUTTON_STATE_CHECKED_PRESSED, &_xinlv_RGB565A8_69x52, NULL, NULL);
    ui->shezhi_imgbtn_2_label = lv_label_create(ui->shezhi_imgbtn_2);
    lv_label_set_text(ui->shezhi_imgbtn_2_label, "");
    lv_label_set_long_mode(ui->shezhi_imgbtn_2_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(ui->shezhi_imgbtn_2_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(ui->shezhi_imgbtn_2, 0, LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_2, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_2, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->shezhi_imgbtn_2, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_2, Part: LV_PART_MAIN, State: LV_STATE_PRESSED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_2, 0, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_2, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_2, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_2, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_2, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_2, 0, LV_PART_MAIN|LV_STATE_PRESSED);

    //Write style for shezhi_imgbtn_2, Part: LV_PART_MAIN, State: LV_STATE_CHECKED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_2, 0, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_2, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_2, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_2, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_2, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_2, 0, LV_PART_MAIN|LV_STATE_CHECKED);

    //Write style for shezhi_imgbtn_2, Part: LV_PART_MAIN, State: LV_IMAGEBUTTON_STATE_RELEASED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_2, 0, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_2, 255, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);

    //Write codes shezhi_imgbtn_3
    ui->shezhi_imgbtn_3 = lv_imagebutton_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_imgbtn_3, 4, 150);
    lv_obj_set_size(ui->shezhi_imgbtn_3, 55, 45);
    lv_obj_add_flag(ui->shezhi_imgbtn_3, LV_OBJ_FLAG_CHECKABLE);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_3, LV_IMAGEBUTTON_STATE_RELEASED, &_sleep_RGB565A8_55x45, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_3, LV_IMAGEBUTTON_STATE_PRESSED, &_sleep_RGB565A8_55x45, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_3, LV_IMAGEBUTTON_STATE_CHECKED_RELEASED, &_sleep_RGB565A8_55x45, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_3, LV_IMAGEBUTTON_STATE_CHECKED_PRESSED, &_sleep_RGB565A8_55x45, NULL, NULL);
    ui->shezhi_imgbtn_3_label = lv_label_create(ui->shezhi_imgbtn_3);
    lv_label_set_text(ui->shezhi_imgbtn_3_label, "");
    lv_label_set_long_mode(ui->shezhi_imgbtn_3_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(ui->shezhi_imgbtn_3_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(ui->shezhi_imgbtn_3, 0, LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_3, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_3, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_3, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_3, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->shezhi_imgbtn_3, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_3, Part: LV_PART_MAIN, State: LV_STATE_PRESSED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_3, 0, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_3, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_3, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_3, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_3, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_3, 0, LV_PART_MAIN|LV_STATE_PRESSED);

    //Write style for shezhi_imgbtn_3, Part: LV_PART_MAIN, State: LV_STATE_CHECKED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_3, 0, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_3, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_3, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_3, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_3, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_3, 0, LV_PART_MAIN|LV_STATE_CHECKED);

    //Write style for shezhi_imgbtn_3, Part: LV_PART_MAIN, State: LV_IMAGEBUTTON_STATE_RELEASED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_3, 0, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_3, 255, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);

    //Write codes shezhi_imgbtn_4
    ui->shezhi_imgbtn_4 = lv_imagebutton_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_imgbtn_4, 123, 150);
    lv_obj_set_size(ui->shezhi_imgbtn_4, 56, 45);
    lv_obj_add_flag(ui->shezhi_imgbtn_4, LV_OBJ_FLAG_CHECKABLE);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_4, LV_IMAGEBUTTON_STATE_RELEASED, &_yundong_RGB565A8_56x45, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_4, LV_IMAGEBUTTON_STATE_PRESSED, &_yundong_RGB565A8_56x45, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_4, LV_IMAGEBUTTON_STATE_CHECKED_RELEASED, &_yundong_RGB565A8_56x45, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_4, LV_IMAGEBUTTON_STATE_CHECKED_PRESSED, &_yundong_RGB565A8_56x45, NULL, NULL);
    ui->shezhi_imgbtn_4_label = lv_label_create(ui->shezhi_imgbtn_4);
    lv_label_set_text(ui->shezhi_imgbtn_4_label, "");
    lv_label_set_long_mode(ui->shezhi_imgbtn_4_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(ui->shezhi_imgbtn_4_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(ui->shezhi_imgbtn_4, 0, LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_4, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_4, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_4, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_4, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->shezhi_imgbtn_4, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_4, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_4, Part: LV_PART_MAIN, State: LV_STATE_PRESSED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_4, 0, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_4, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_4, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_4, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_4, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_4, 0, LV_PART_MAIN|LV_STATE_PRESSED);

    //Write style for shezhi_imgbtn_4, Part: LV_PART_MAIN, State: LV_STATE_CHECKED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_4, 0, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_4, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_4, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_4, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_4, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_4, 0, LV_PART_MAIN|LV_STATE_CHECKED);

    //Write style for shezhi_imgbtn_4, Part: LV_PART_MAIN, State: LV_IMAGEBUTTON_STATE_RELEASED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_4, 0, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_4, 255, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);

    //Write codes shezhi_spangroup_3
    ui->shezhi_spangroup_3 = lv_spangroup_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_spangroup_3, 67, 91);
    lv_obj_set_size(ui->shezhi_spangroup_3, 50, 27);
    lv_spangroup_set_align(ui->shezhi_spangroup_3, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->shezhi_spangroup_3, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->shezhi_spangroup_3, LV_SPAN_MODE_BREAK);
    //create span
    ui->shezhi_spangroup_3_span = lv_spangroup_new_span(ui->shezhi_spangroup_3);
    lv_span_set_text(ui->shezhi_spangroup_3_span, "心率");
    lv_style_set_text_color(lv_span_get_style(ui->shezhi_spangroup_3_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->shezhi_spangroup_3_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->shezhi_spangroup_3_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_shezhi_spangroup_3_main_main_default
    static lv_style_t style_shezhi_spangroup_3_main_main_default;
    ui_init_style(&style_shezhi_spangroup_3_main_main_default);

    lv_style_set_border_width(&style_shezhi_spangroup_3_main_main_default, 0);
    lv_style_set_radius(&style_shezhi_spangroup_3_main_main_default, 0);
    lv_style_set_bg_opa(&style_shezhi_spangroup_3_main_main_default, 0);
    lv_style_set_pad_top(&style_shezhi_spangroup_3_main_main_default, 0);
    lv_style_set_pad_right(&style_shezhi_spangroup_3_main_main_default, 0);
    lv_style_set_pad_bottom(&style_shezhi_spangroup_3_main_main_default, 0);
    lv_style_set_pad_left(&style_shezhi_spangroup_3_main_main_default, 0);
    lv_style_set_shadow_width(&style_shezhi_spangroup_3_main_main_default, 0);
    lv_obj_add_style(ui->shezhi_spangroup_3, &style_shezhi_spangroup_3_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->shezhi_spangroup_3);

    //Write codes shezhi_spangroup_4
    ui->shezhi_spangroup_4 = lv_spangroup_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_spangroup_4, 185, 91);
    lv_obj_set_size(ui->shezhi_spangroup_4, 50, 27);
    lv_spangroup_set_align(ui->shezhi_spangroup_4, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->shezhi_spangroup_4, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->shezhi_spangroup_4, LV_SPAN_MODE_BREAK);
    //create span
    ui->shezhi_spangroup_4_span = lv_spangroup_new_span(ui->shezhi_spangroup_4);
    lv_span_set_text(ui->shezhi_spangroup_4_span, "血氧");
    lv_style_set_text_color(lv_span_get_style(ui->shezhi_spangroup_4_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->shezhi_spangroup_4_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->shezhi_spangroup_4_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_shezhi_spangroup_4_main_main_default
    static lv_style_t style_shezhi_spangroup_4_main_main_default;
    ui_init_style(&style_shezhi_spangroup_4_main_main_default);

    lv_style_set_border_width(&style_shezhi_spangroup_4_main_main_default, 0);
    lv_style_set_radius(&style_shezhi_spangroup_4_main_main_default, 0);
    lv_style_set_bg_opa(&style_shezhi_spangroup_4_main_main_default, 0);
    lv_style_set_pad_top(&style_shezhi_spangroup_4_main_main_default, 0);
    lv_style_set_pad_right(&style_shezhi_spangroup_4_main_main_default, 0);
    lv_style_set_pad_bottom(&style_shezhi_spangroup_4_main_main_default, 0);
    lv_style_set_pad_left(&style_shezhi_spangroup_4_main_main_default, 0);
    lv_style_set_shadow_width(&style_shezhi_spangroup_4_main_main_default, 0);
    lv_obj_add_style(ui->shezhi_spangroup_4, &style_shezhi_spangroup_4_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->shezhi_spangroup_4);

    //Write codes shezhi_spangroup_5
    ui->shezhi_spangroup_5 = lv_spangroup_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_spangroup_5, 67, 154);
    lv_obj_set_size(ui->shezhi_spangroup_5, 50, 27);
    lv_spangroup_set_align(ui->shezhi_spangroup_5, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->shezhi_spangroup_5, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->shezhi_spangroup_5, LV_SPAN_MODE_BREAK);
    //create span
    ui->shezhi_spangroup_5_span = lv_spangroup_new_span(ui->shezhi_spangroup_5);
    lv_span_set_text(ui->shezhi_spangroup_5_span, "睡眠");
    lv_style_set_text_color(lv_span_get_style(ui->shezhi_spangroup_5_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->shezhi_spangroup_5_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->shezhi_spangroup_5_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_shezhi_spangroup_5_main_main_default
    static lv_style_t style_shezhi_spangroup_5_main_main_default;
    ui_init_style(&style_shezhi_spangroup_5_main_main_default);

    lv_style_set_border_width(&style_shezhi_spangroup_5_main_main_default, 0);
    lv_style_set_radius(&style_shezhi_spangroup_5_main_main_default, 0);
    lv_style_set_bg_opa(&style_shezhi_spangroup_5_main_main_default, 0);
    lv_style_set_pad_top(&style_shezhi_spangroup_5_main_main_default, 0);
    lv_style_set_pad_right(&style_shezhi_spangroup_5_main_main_default, 0);
    lv_style_set_pad_bottom(&style_shezhi_spangroup_5_main_main_default, 0);
    lv_style_set_pad_left(&style_shezhi_spangroup_5_main_main_default, 0);
    lv_style_set_shadow_width(&style_shezhi_spangroup_5_main_main_default, 0);
    lv_obj_add_style(ui->shezhi_spangroup_5, &style_shezhi_spangroup_5_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->shezhi_spangroup_5);

    //Write codes shezhi_spangroup_6
    ui->shezhi_spangroup_6 = lv_spangroup_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_spangroup_6, 185, 154);
    lv_obj_set_size(ui->shezhi_spangroup_6, 50, 27);
    lv_spangroup_set_align(ui->shezhi_spangroup_6, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->shezhi_spangroup_6, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->shezhi_spangroup_6, LV_SPAN_MODE_BREAK);
    //create span
    ui->shezhi_spangroup_6_span = lv_spangroup_new_span(ui->shezhi_spangroup_6);
    lv_span_set_text(ui->shezhi_spangroup_6_span, "运动\n");
    lv_style_set_text_color(lv_span_get_style(ui->shezhi_spangroup_6_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->shezhi_spangroup_6_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->shezhi_spangroup_6_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_shezhi_spangroup_6_main_main_default
    static lv_style_t style_shezhi_spangroup_6_main_main_default;
    ui_init_style(&style_shezhi_spangroup_6_main_main_default);

    lv_style_set_border_width(&style_shezhi_spangroup_6_main_main_default, 0);
    lv_style_set_radius(&style_shezhi_spangroup_6_main_main_default, 0);
    lv_style_set_bg_opa(&style_shezhi_spangroup_6_main_main_default, 0);
    lv_style_set_pad_top(&style_shezhi_spangroup_6_main_main_default, 0);
    lv_style_set_pad_right(&style_shezhi_spangroup_6_main_main_default, 0);
    lv_style_set_pad_bottom(&style_shezhi_spangroup_6_main_main_default, 0);
    lv_style_set_pad_left(&style_shezhi_spangroup_6_main_main_default, 0);
    lv_style_set_shadow_width(&style_shezhi_spangroup_6_main_main_default, 0);
    lv_obj_add_style(ui->shezhi_spangroup_6, &style_shezhi_spangroup_6_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->shezhi_spangroup_6);

    //Write codes shezhi_spangroup_7
    ui->shezhi_spangroup_7 = lv_spangroup_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_spangroup_7, 75, 225);
    lv_obj_set_size(ui->shezhi_spangroup_7, 126, 33);
    lv_spangroup_set_align(ui->shezhi_spangroup_7, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->shezhi_spangroup_7, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->shezhi_spangroup_7, LV_SPAN_MODE_BREAK);
    //create span
    ui->shezhi_spangroup_7_span = lv_spangroup_new_span(ui->shezhi_spangroup_7);
    lv_span_set_text(ui->shezhi_spangroup_7_span, "体表温湿度");
    lv_style_set_text_color(lv_span_get_style(ui->shezhi_spangroup_7_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->shezhi_spangroup_7_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->shezhi_spangroup_7_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_shezhi_spangroup_7_main_main_default
    static lv_style_t style_shezhi_spangroup_7_main_main_default;
    ui_init_style(&style_shezhi_spangroup_7_main_main_default);

    lv_style_set_border_width(&style_shezhi_spangroup_7_main_main_default, 0);
    lv_style_set_radius(&style_shezhi_spangroup_7_main_main_default, 0);
    lv_style_set_bg_opa(&style_shezhi_spangroup_7_main_main_default, 0);
    lv_style_set_pad_top(&style_shezhi_spangroup_7_main_main_default, 0);
    lv_style_set_pad_right(&style_shezhi_spangroup_7_main_main_default, 0);
    lv_style_set_pad_bottom(&style_shezhi_spangroup_7_main_main_default, 0);
    lv_style_set_pad_left(&style_shezhi_spangroup_7_main_main_default, 0);
    lv_style_set_shadow_width(&style_shezhi_spangroup_7_main_main_default, 0);
    lv_obj_add_style(ui->shezhi_spangroup_7, &style_shezhi_spangroup_7_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->shezhi_spangroup_7);

    //Write codes shezhi_imgbtn_5
    ui->shezhi_imgbtn_5 = lv_imagebutton_create(ui->shezhi);
    lv_obj_set_pos(ui->shezhi_imgbtn_5, 12, 211);
    lv_obj_set_size(ui->shezhi_imgbtn_5, 55, 49);
    lv_obj_add_flag(ui->shezhi_imgbtn_5, LV_OBJ_FLAG_CHECKABLE);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_5, LV_IMAGEBUTTON_STATE_RELEASED, &_pysis_RGB565A8_55x49, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_5, LV_IMAGEBUTTON_STATE_PRESSED, &_pysis_RGB565A8_55x49, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_5, LV_IMAGEBUTTON_STATE_CHECKED_RELEASED, &_pysis_RGB565A8_55x49, NULL, NULL);
    lv_imagebutton_set_src(ui->shezhi_imgbtn_5, LV_IMAGEBUTTON_STATE_CHECKED_PRESSED, &_pysis_RGB565A8_55x49, NULL, NULL);
    ui->shezhi_imgbtn_5_label = lv_label_create(ui->shezhi_imgbtn_5);
    lv_label_set_text(ui->shezhi_imgbtn_5_label, "");
    lv_label_set_long_mode(ui->shezhi_imgbtn_5_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(ui->shezhi_imgbtn_5_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(ui->shezhi_imgbtn_5, 0, LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_5, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_5, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_5, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_5, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->shezhi_imgbtn_5, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_5, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write style for shezhi_imgbtn_5, Part: LV_PART_MAIN, State: LV_STATE_PRESSED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_5, 0, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_5, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_5, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_5, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_5, 255, LV_PART_MAIN|LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_5, 0, LV_PART_MAIN|LV_STATE_PRESSED);

    //Write style for shezhi_imgbtn_5, Part: LV_PART_MAIN, State: LV_STATE_CHECKED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_5, 0, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_5, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_color(ui->shezhi_imgbtn_5, lv_color_hex(0xFF33FF), LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_font(ui->shezhi_imgbtn_5, &lv_font_ZiTiQuanWeiJunHeiW22_12, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_text_opa(ui->shezhi_imgbtn_5, 255, LV_PART_MAIN|LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(ui->shezhi_imgbtn_5, 0, LV_PART_MAIN|LV_STATE_CHECKED);

    //Write style for shezhi_imgbtn_5, Part: LV_PART_MAIN, State: LV_IMAGEBUTTON_STATE_RELEASED.
    lv_obj_set_style_image_recolor_opa(ui->shezhi_imgbtn_5, 0, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);
    lv_obj_set_style_image_opa(ui->shezhi_imgbtn_5, 255, LV_PART_MAIN|LV_IMAGEBUTTON_STATE_RELEASED);

    //The custom code of shezhi.


    //Update current screen layout.
    lv_obj_update_layout(ui->shezhi);

    //Init events for screen.
    events_init_shezhi(ui);
}
