/*
* 设置 / 小电视 入口页（严格按 GUI Guider 设计稿导出，2026-11-02）
*
* 设计稿（ESP32S3Watch.guiguider → OTAandother）：
*   imgbtn_2  齿轮图标 70x60  @ (27, 29)   图片 import/image/shezhi.png
*   label_1   "设置"  85x24  @ (19, 103)  ZiTiQuanWeiJunHeiW22 18px
*   imgbtn_3  电视图标 69x62  @ (135, 27)  图片 import/image/dianshi.png
*   label_2   "小电视" 85x24  @ (128, 103) ZiTiQuanWeiJunHeiW22 18px
*   imgbtn_4  音乐图标 70x60  @ (27, 151)  图片 import/image/music.png
*   label_3   "音乐"  85x24  @ (19, 224)  ZiTiQuanWeiJunHeiW22 18px
*
* 设计稿里三个图标是 imgbtn（带 pressed/checked 图），但只提供了 released 一张，
* 所以这里用 lv_image + CLICKABLE 实现：视觉一致，点击事件在 lv_ui_guider.c 的
* patch_otaandother() 里挂载。
*/

#include "lvgl.h"
#include <stdio.h>
#include "gui_guider.h"
#include "events_init.h"
#include "widgets_init.h"
#include "custom.h"


void setup_scr_OTAandother(lv_ui *ui)
{
    //Write codes OTAandother
    ui->OTAandother = lv_obj_create(NULL);
    lv_obj_set_size(ui->OTAandother, 240, 280);
    lv_obj_set_scrollbar_mode(ui->OTAandother, LV_SCROLLBAR_MODE_OFF);

    //Write style for OTAandother, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_bg_opa(ui->OTAandother, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui->OTAandother, lv_color_hex(0xffffff), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->OTAandother, LV_GRAD_DIR_NONE, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes OTAandother_label_2  ("小电视")
    ui->OTAandother_label_2 = lv_label_create(ui->OTAandother);
    lv_obj_set_pos(ui->OTAandother_label_2, 128, 103);
    lv_obj_set_size(ui->OTAandother_label_2, 85, 24);
    lv_label_set_text(ui->OTAandother_label_2, "小电视");
    lv_label_set_long_mode(ui->OTAandother_label_2, LV_LABEL_LONG_WRAP);

    //Write style for OTAandother_label_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_border_width(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->OTAandother_label_2, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->OTAandother_label_2, &lv_font_zi18_ota, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->OTAandother_label_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_line_space(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->OTAandother_label_2, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->OTAandother_label_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes OTAandother_imgbtn_3  (电视图标)
    ui->OTAandother_imgbtn_3 = lv_image_create(ui->OTAandother);
    lv_obj_set_pos(ui->OTAandother_imgbtn_3, 135, 27);
    lv_obj_set_size(ui->OTAandother_imgbtn_3, 69, 62);
    lv_obj_add_flag(ui->OTAandother_imgbtn_3, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->OTAandother_imgbtn_3, &_dianshi_RGB565A8_69x62);
    lv_image_set_pivot(ui->OTAandother_imgbtn_3, 50, 50);
    lv_image_set_rotation(ui->OTAandother_imgbtn_3, 0);

    //Write style for OTAandother_imgbtn_3, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->OTAandother_imgbtn_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->OTAandother_imgbtn_3, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes OTAandother_label_3  ("音乐")
    ui->OTAandother_label_3 = lv_label_create(ui->OTAandother);
    lv_obj_set_pos(ui->OTAandother_label_3, 19, 224);
    lv_obj_set_size(ui->OTAandother_label_3, 85, 24);
    lv_label_set_text(ui->OTAandother_label_3, "音乐");
    lv_label_set_long_mode(ui->OTAandother_label_3, LV_LABEL_LONG_WRAP);

    //Write style for OTAandother_label_3, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_border_width(ui->OTAandother_label_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->OTAandother_label_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->OTAandother_label_3, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->OTAandother_label_3, &lv_font_zi18_ota, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->OTAandother_label_3, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->OTAandother_label_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_line_space(ui->OTAandother_label_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->OTAandother_label_3, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->OTAandother_label_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(ui->OTAandother_label_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->OTAandother_label_3, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes OTAandother_imgbtn_4  (音乐图标)
    ui->OTAandother_imgbtn_4 = lv_image_create(ui->OTAandother);
    lv_obj_set_pos(ui->OTAandother_imgbtn_4, 27, 151);
    lv_obj_set_size(ui->OTAandother_imgbtn_4, 70, 60);
    lv_obj_add_flag(ui->OTAandother_imgbtn_4, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->OTAandother_imgbtn_4, &_music_RGB565A8_70x60);
    lv_image_set_pivot(ui->OTAandother_imgbtn_4, 50, 50);
    lv_image_set_rotation(ui->OTAandother_imgbtn_4, 0);

    //Write style for OTAandother_imgbtn_4, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->OTAandother_imgbtn_4, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->OTAandother_imgbtn_4, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes OTAandother_label_1  ("设置")
    ui->OTAandother_label_1 = lv_label_create(ui->OTAandother);
    lv_obj_set_pos(ui->OTAandother_label_1, 19, 103);
    lv_obj_set_size(ui->OTAandother_label_1, 85, 24);
    lv_label_set_text(ui->OTAandother_label_1, "设置");
    lv_label_set_long_mode(ui->OTAandother_label_1, LV_LABEL_LONG_WRAP);

    //Write style for OTAandother_label_1, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_border_width(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui->OTAandother_label_1, lv_color_hex(0x000000), LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui->OTAandother_label_1, &lv_font_zi18_ota, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui->OTAandother_label_1, 255, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_letter_space(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_line_space(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui->OTAandother_label_1, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->OTAandother_label_1, 0, LV_PART_MAIN|LV_STATE_DEFAULT);

    //Write codes OTAandother_imgbtn_2  (齿轮图标)
    ui->OTAandother_imgbtn_2 = lv_image_create(ui->OTAandother);
    lv_obj_set_pos(ui->OTAandother_imgbtn_2, 27, 29);
    lv_obj_set_size(ui->OTAandother_imgbtn_2, 70, 60);
    lv_obj_add_flag(ui->OTAandother_imgbtn_2, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(ui->OTAandother_imgbtn_2, &_shezhi_RGB565A8_70x60);
    lv_image_set_pivot(ui->OTAandother_imgbtn_2, 50, 50);
    lv_image_set_rotation(ui->OTAandother_imgbtn_2, 0);

    //Write style for OTAandother_imgbtn_2, Part: LV_PART_MAIN, State: LV_STATE_DEFAULT.
    lv_obj_set_style_image_recolor_opa(ui->OTAandother_imgbtn_2, 0, LV_PART_MAIN|LV_STATE_DEFAULT);
    lv_obj_set_style_image_opa(ui->OTAandother_imgbtn_2, 255, LV_PART_MAIN|LV_STATE_DEFAULT);

    //The custom code of OTAandother.


    //Update current screen layout.
    lv_obj_update_layout(ui->OTAandother);
}
