#pragma once

#include <stdbool.h>
#include <stdint.h>

/* 首页壁纸 + 文字颜色（网页下发，尺寸固定 240x280 RGB565） */

void Wallpaper_Init(void);                    /* UI 初始化后调用一次 */
bool Wallpaper_StartDownload(const char *url); /* 后台下载 wp.bin，成功后自动换上 */
void Wallpaper_SetTextColor(uint32_t rgb);     /* 首页所有文字+图标统一改色，如 0x1F2937 */
uint32_t Wallpaper_TextColor(void);            /* 当前生效颜色（没设置过=0x000000） */
bool Wallpaper_HasCustom(void);                /* 是否已换上自定义壁纸 */

/* 给手表自带的网页上传用：拿可写缓冲 → 填满 134400 字节 → 提交（自动落盘 + 重绘） */
uint8_t *Wallpaper_UploadBuffer(void);
bool     Wallpaper_CommitUpload(void);

/* 新屏创建后立刻调用（LVGL 线程、渲染前）：同步套回壁纸/字色，避免闪一帧默认图 */
void Wallpaper_ApplyNow(void);
void Wallpaper_OnPageChanged(void);
