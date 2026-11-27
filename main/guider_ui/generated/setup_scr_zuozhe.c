/*
* 久坐提醒页（GUI Guider 新增，2026-11-02）。
* 设计稿只有背景 + 顶部标题 + 中间图片；计时/开关/间隔按钮在
* lv_ui_guider.c 的 patch_zuozhe() 里动态创建。
*/

#include "lvgl.h"
#include <stdio.h>
#include "gui_guider.h"
#include "events_init.h"
#include "widgets_init.h"
#include "custom.h"


void setup_scr_zuozhe(lv_ui *ui)
{
    //Write codes zuozhe
    ui->zuozhe = lv_obj_create(NULL);
    lv_obj_set_size(ui->zuozhe, 240, 280);
    lv_obj_set_scrollbar_mode(ui->zuozhe, LV_SCROLLBAR_MODE_OFF);

    //Write style for zuozhe, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->zuozhe, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->zuozhe, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->zuozhe, LV_GRAD_DIR_HOR, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_color(ui->zuozhe, lv_color_hex(0xa1c1dc), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_main_stop(ui->zuozhe, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_stop(ui->zuozhe, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes zuozhe_spangroup_1
    ui->zuozhe_spangroup_1 = lv_spangroup_create(ui->zuozhe);
    lv_obj_set_pos(ui->zuozhe_spangroup_1, 72, 16);
    lv_obj_set_size(ui->zuozhe_spangroup_1, 96, 24);
    lv_spangroup_set_align(ui->zuozhe_spangroup_1, LV_TEXT_ALIGN_LEFT);
    lv_spangroup_set_overflow(ui->zuozhe_spangroup_1, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_mode(ui->zuozhe_spangroup_1, LV_SPAN_MODE_BREAK);
    //create span
    ui->zuozhe_spangroup_1_span = lv_spangroup_new_span(ui->zuozhe_spangroup_1);
    lv_span_set_text(ui->zuozhe_spangroup_1_span, "久坐提醒");
    lv_style_set_text_color(lv_span_get_style(ui->zuozhe_spangroup_1_span), lv_color_hex(0x000000));
    lv_style_set_text_decor(lv_span_get_style(ui->zuozhe_spangroup_1_span), LV_TEXT_DECOR_NONE);
    lv_style_set_text_font(lv_span_get_style(ui->zuozhe_spangroup_1_span), &lv_font_zi22_sed);

    //Write style state: LV_STATE_DEFAULT for &style_zuozhe_spangroup_1_main_main_default
    static lv_style_t style_zuozhe_spangroup_1_main_main_default;
    ui_init_style(&style_zuozhe_spangroup_1_main_main_default);

    lv_style_set_border_width(&style_zuozhe_spangroup_1_main_main_default, 0);
    lv_style_set_radius(&style_zuozhe_spangroup_1_main_main_default, 0);
    lv_style_set_bg_opa(&style_zuozhe_spangroup_1_main_main_default, 0);
    lv_style_set_pad_top(&style_zuozhe_spangroup_1_main_main_default, 0);
    lv_style_set_pad_right(&style_zuozhe_spangroup_1_main_main_default, 0);
    lv_style_set_pad_bottom(&style_zuozhe_spangroup_1_main_main_default, 0);
    lv_style_set_pad_left(&style_zuozhe_spangroup_1_main_main_default, 0);
    lv_style_set_shadow_width(&style_zuozhe_spangroup_1_main_main_default, 0);
    lv_obj_add_style(ui->zuozhe_spangroup_1, &style_zuozhe_spangroup_1_main_main_default, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_spangroup_refr_mode(ui->zuozhe_spangroup_1);

    //Write codes zuozhe_img_1
    ui->zuozhe_img_1 = lv_image_create(ui->zuozhe);
    lv_obj_set_pos(ui->zuozhe_img_1, 72, 58);
    lv_obj_set_size(ui->zuozhe_img_1, 93, 80);
    lv_obj_add_flag(ui->zuozhe_img_1, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->zuozhe_img_1, &_zuozhe_RGB565A8_93x80);
    lv_image_set_pivot(ui->zuozhe_img_1, 50, 50);
    lv_image_set_rotation(ui->zuozhe_img_1, 0);

    //Write style for zuozhe_img_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->zuozhe_img_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->zuozhe_img_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //The custom code of zuozhe.


    //Update current screen layout.
    lv_obj_update_layout(ui->zuozhe);
}
