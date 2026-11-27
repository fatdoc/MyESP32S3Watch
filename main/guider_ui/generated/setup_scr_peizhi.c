/*
 * 配置页（联网 + 上传间隔）。
 * GUI Guider 里这个屏幕目前是空的，这里只建屏幕并套上设计里的竖直渐变背景；
 * 具体控件在适配层 lv_ui_guider.c 的 patch_peizhi() 里创建。
 */
#include "lvgl.h"
#include "gui_guider.h"

void setup_scr_peizhi(lv_ui *ui)
{
    ui->peizhi = lv_obj_create(NULL);
    lv_obj_set_size(ui->peizhi, 240, 280);
    lv_obj_set_scrollbar_mode(ui->peizhi, LV_SCROLLBAR_MODE_OFF);

    lv_obj_set_style_bg_color(ui->peizhi, lv_color_hex(0x60adf3), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_color(ui->peizhi, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_grad_dir(ui->peizhi, LV_GRAD_DIR_VER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui->peizhi, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui->peizhi, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(ui->peizhi, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(ui->peizhi, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ui->peizhi, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_update_layout(ui->peizhi);
}
