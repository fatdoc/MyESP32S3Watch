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



void setup_scr_xinlv(lv_ui *ui)
{
    //Write codes xinlv
    ui->xinlv = lv_obj_create(NULL);
    lv_obj_set_size(ui->xinlv, 240, 280);
    lv_obj_set_scrollbar_mode(ui->xinlv, LV_SCROLLBAR_MODE_OFF);

    //Write style for xinlv, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->xinlv, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->xinlv, lv_color_hex(0xb18c8c), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->xinlv, LV_GRAD_DIR_HOR, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_color(ui->xinlv, lv_color_hex(0xe34f65), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_main_stop(ui->xinlv, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_stop(ui->xinlv, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes xinlv_img_1
    ui->xinlv_img_1 = lv_image_create(ui->xinlv);
    lv_obj_set_pos(ui->xinlv_img_1, 66, 41);
    lv_obj_set_size(ui->xinlv_img_1, 113, 100);
    lv_obj_add_flag(ui->xinlv_img_1, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->xinlv_img_1, &_a6c4595c9d52bfb5f5f37fbec1ece6b6_RGB565A8_113x100);
    lv_image_set_pivot(ui->xinlv_img_1, 50,50);
    lv_image_set_rotation(ui->xinlv_img_1, 0);

    //Write style for xinlv_img_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->xinlv_img_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->xinlv_img_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes xinlv_img_2
    ui->xinlv_img_2 = lv_image_create(ui->xinlv);
    lv_obj_set_pos(ui->xinlv_img_2, 56, 165);
    lv_obj_set_size(ui->xinlv_img_2, 133, 41);
    lv_obj_add_flag(ui->xinlv_img_2, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->xinlv_img_2, &_41905fa26b96cc15a397b14f18fd82cd_RGB565A8_133x41);
    lv_image_set_pivot(ui->xinlv_img_2, 50,50);
    lv_image_set_rotation(ui->xinlv_img_2, 0);

    //Write style for xinlv_img_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->xinlv_img_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->xinlv_img_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes xinlv_spangroup_1
    ui->xinlv_spangroup_1 = lv_spangroup_create(ui->xinlv);
    lv_obj_set_pos(ui->xinlv_spangroup_1, 97, 11);
    lv_obj_set_size(ui->xinlv_spangroup_1, 51, 30);
    lv_spangroup_set_align(ui->xinlv_spangroup_1, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->xinlv_spangroup_1, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->xinlv_spangroup_1, LV_SPAN_MODE_BREAK);
    //create span
    ui->xinlv_spangroup_1_span = lv_spangroup_new_span(ui->xinlv_spangroup_1);
    lv_span_set_text(ui->xinlv_spangroup_1_span, "心率");
    lv_style_set_text_color(lv_span_get_style(ui->xinlv_spangroup_1_span), lv_color_hex(0xffffff));
    lv_style_set_text_decor(lv_span_get_style(ui->xinlv_spangroup_1_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->xinlv_spangroup_1_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_xinlv_spangroup_1_main_main_default
    static lv_style_t style_xinlv_spangroup_1_main_main_default;
    ui_init_style(&style_xinlv_spangroup_1_main_main_default);

    lv_style_set_border_width(&style_xinlv_spangroup_1_main_main_default, 0);
    lv_style_set_radius(&style_xinlv_spangroup_1_main_main_default, 0);
    lv_style_set_bg_opa(&style_xinlv_spangroup_1_main_main_default, 0);
    lv_style_set_pad_top(&style_xinlv_spangroup_1_main_main_default, 0);
    lv_style_set_pad_right(&style_xinlv_spangroup_1_main_main_default, 0);
    lv_style_set_pad_bottom(&style_xinlv_spangroup_1_main_main_default, 0);
    lv_style_set_pad_left(&style_xinlv_spangroup_1_main_main_default, 0);
    lv_style_set_shadow_width(&style_xinlv_spangroup_1_main_main_default, 0);
    lv_obj_add_style(ui->xinlv_spangroup_1, &style_xinlv_spangroup_1_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->xinlv_spangroup_1);

    //Write codes xinlv_spangroup_2
    ui->xinlv_spangroup_2 = lv_spangroup_create(ui->xinlv);
    lv_obj_set_pos(ui->xinlv_spangroup_2, 45, 234);
    lv_obj_set_size(ui->xinlv_spangroup_2, 150, 29);
    lv_spangroup_set_align(ui->xinlv_spangroup_2, LV_TEXT_ALIGN_CENTER);
    lv_spangroup_set_overflow(ui->xinlv_spangroup_2, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->xinlv_spangroup_2, LV_SPAN_MODE_FIXED);
    //create span
    ui->xinlv_spangroup_2_span = lv_spangroup_new_span(ui->xinlv_spangroup_2);
    lv_span_set_text(ui->xinlv_spangroup_2_span, "--");
    lv_style_set_text_color(lv_span_get_style(ui->xinlv_spangroup_2_span), lv_color_hex(0xffffff));
    lv_style_set_text_decor(lv_span_get_style(ui->xinlv_spangroup_2_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->xinlv_spangroup_2_span), &lv_font_ZiTiQuanWeiJunHeiW22_24);

    //Write style state: LV_STATE_DEFAULT for &style_xinlv_spangroup_2_main_main_default
    static lv_style_t style_xinlv_spangroup_2_main_main_default;
    ui_init_style(&style_xinlv_spangroup_2_main_main_default);

    lv_style_set_border_width(&style_xinlv_spangroup_2_main_main_default, 0);
    lv_style_set_radius(&style_xinlv_spangroup_2_main_main_default, 0);
    lv_style_set_bg_opa(&style_xinlv_spangroup_2_main_main_default, 0);
    lv_style_set_pad_top(&style_xinlv_spangroup_2_main_main_default, 0);
    lv_style_set_pad_right(&style_xinlv_spangroup_2_main_main_default, 0);
    lv_style_set_pad_bottom(&style_xinlv_spangroup_2_main_main_default, 0);
    lv_style_set_pad_left(&style_xinlv_spangroup_2_main_main_default, 0);
    lv_style_set_shadow_width(&style_xinlv_spangroup_2_main_main_default, 0);
    lv_obj_add_style(ui->xinlv_spangroup_2, &style_xinlv_spangroup_2_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->xinlv_spangroup_2);

    //The custom code of xinlv.


    //Update current screen layout.
    lv_obj_update_layout(ui->xinlv);

    //Init events for screen.
    events_init_xinlv(ui);
}
