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



void setup_scr_xueyang(lv_ui *ui)
{
    //Write codes xueyang
    ui->xueyang = lv_obj_create(NULL);
    lv_obj_set_size(ui->xueyang, 240, 280);
    lv_obj_set_scrollbar_mode(ui->xueyang, LV_SCROLLBAR_MODE_OFF);

    //Write style for xueyang, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->xueyang, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->xueyang, lv_color_hex(0xa74040), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->xueyang, LV_GRAD_DIR_HOR, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_color(ui->xueyang, lv_color_hex(0x8b5959), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_main_stop(ui->xueyang, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_stop(ui->xueyang, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes xueyang_img_1
    ui->xueyang_img_1 = lv_image_create(ui->xueyang);
    lv_obj_set_pos(ui->xueyang_img_1, 70, 41);
    lv_obj_set_size(ui->xueyang_img_1, 104, 105);
    lv_obj_add_flag(ui->xueyang_img_1, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->xueyang_img_1, &_xinlv_RGB565A8_104x105);
    lv_image_set_pivot(ui->xueyang_img_1, 50,50);
    lv_image_set_rotation(ui->xueyang_img_1, 0);

    //Write style for xueyang_img_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->xueyang_img_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->xueyang_img_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes xueyang_spangroup_1
    ui->xueyang_spangroup_1 = lv_spangroup_create(ui->xueyang);
    lv_obj_set_pos(ui->xueyang_spangroup_1, 96, 11);
    lv_obj_set_size(ui->xueyang_spangroup_1, 51, 30);
    lv_spangroup_set_align(ui->xueyang_spangroup_1, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->xueyang_spangroup_1, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->xueyang_spangroup_1, LV_SPAN_MODE_BREAK);
    //create span
    ui->xueyang_spangroup_1_span = lv_spangroup_new_span(ui->xueyang_spangroup_1);
    lv_span_set_text(ui->xueyang_spangroup_1_span, "血氧");
    lv_style_set_text_color(lv_span_get_style(ui->xueyang_spangroup_1_span), lv_color_hex(0xffffff));
    lv_style_set_text_decor(lv_span_get_style(ui->xueyang_spangroup_1_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->xueyang_spangroup_1_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_xueyang_spangroup_1_main_main_default
    static lv_style_t style_xueyang_spangroup_1_main_main_default;
    ui_init_style(&style_xueyang_spangroup_1_main_main_default);

    lv_style_set_border_width(&style_xueyang_spangroup_1_main_main_default, 0);
    lv_style_set_radius(&style_xueyang_spangroup_1_main_main_default, 0);
    lv_style_set_bg_opa(&style_xueyang_spangroup_1_main_main_default, 0);
    lv_style_set_pad_top(&style_xueyang_spangroup_1_main_main_default, 0);
    lv_style_set_pad_right(&style_xueyang_spangroup_1_main_main_default, 0);
    lv_style_set_pad_bottom(&style_xueyang_spangroup_1_main_main_default, 0);
    lv_style_set_pad_left(&style_xueyang_spangroup_1_main_main_default, 0);
    lv_style_set_shadow_width(&style_xueyang_spangroup_1_main_main_default, 0);
    lv_obj_add_style(ui->xueyang_spangroup_1, &style_xueyang_spangroup_1_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->xueyang_spangroup_1);

    //Write codes xueyang_img_2
    ui->xueyang_img_2 = lv_image_create(ui->xueyang);
    lv_obj_set_pos(ui->xueyang_img_2, 92, 154);
    lv_obj_set_size(ui->xueyang_img_2, 59, 37);
    lv_obj_add_flag(ui->xueyang_img_2, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->xueyang_img_2, &_fei_RGB565A8_59x37);
    lv_image_set_pivot(ui->xueyang_img_2, 50,50);
    lv_image_set_rotation(ui->xueyang_img_2, 0);

    //Write style for xueyang_img_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->xueyang_img_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->xueyang_img_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes xueyang_spangroup_2
    ui->xueyang_spangroup_2 = lv_spangroup_create(ui->xueyang);
    lv_obj_set_pos(ui->xueyang_spangroup_2, 60, 215);
    lv_obj_set_size(ui->xueyang_spangroup_2, 120, 28);
    lv_spangroup_set_align(ui->xueyang_spangroup_2, LV_TEXT_ALIGN_CENTER);
    lv_spangroup_set_overflow(ui->xueyang_spangroup_2, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->xueyang_spangroup_2, LV_SPAN_MODE_FIXED);
    //create span
    ui->xueyang_spangroup_2_span = lv_spangroup_new_span(ui->xueyang_spangroup_2);
    lv_span_set_text(ui->xueyang_spangroup_2_span, "--");
    lv_style_set_text_color(lv_span_get_style(ui->xueyang_spangroup_2_span), lv_color_hex(0xffffff));
    lv_style_set_text_decor(lv_span_get_style(ui->xueyang_spangroup_2_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->xueyang_spangroup_2_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_xueyang_spangroup_2_main_main_default
    static lv_style_t style_xueyang_spangroup_2_main_main_default;
    ui_init_style(&style_xueyang_spangroup_2_main_main_default);

    lv_style_set_border_width(&style_xueyang_spangroup_2_main_main_default, 0);
    lv_style_set_radius(&style_xueyang_spangroup_2_main_main_default, 0);
    lv_style_set_bg_opa(&style_xueyang_spangroup_2_main_main_default, 0);
    lv_style_set_pad_top(&style_xueyang_spangroup_2_main_main_default, 0);
    lv_style_set_pad_right(&style_xueyang_spangroup_2_main_main_default, 0);
    lv_style_set_pad_bottom(&style_xueyang_spangroup_2_main_main_default, 0);
    lv_style_set_pad_left(&style_xueyang_spangroup_2_main_main_default, 0);
    lv_style_set_shadow_width(&style_xueyang_spangroup_2_main_main_default, 0);
    lv_obj_add_style(ui->xueyang_spangroup_2, &style_xueyang_spangroup_2_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->xueyang_spangroup_2);

    //The custom code of xueyang.


    //Update current screen layout.
    lv_obj_update_layout(ui->xueyang);

    //Init events for screen.
    events_init_xueyang(ui);
}
