/*
 * 消息图片解码：base64(JPEG 160×90) → RGB565（28800 字节）
 *
 * 数据来源是云平台下发的物模型字符串属性 message_img（网页把 canvas 转成 JPEG 再 base64）。
 * 手表这边复用小电视那套 esp_new_jpeg 解码库（乐鑫官方预编译 .a），输出直接写进
 * lv_ui 的后台缓冲，再由 lv_ui_show_message_image() 提交显示。
 */
#include "Inc/msg_image.h"
#include "Inc/lv_ui.h"                 /* LV_MSG_IMG_W/H、lv_ui_msg_image_back */

#include "esp_heap_caps.h"
#include "esp_jpeg_dec.h"
#include "esp_log.h"
#include "mbedtls/base64.h"

#include <string.h>

static const char *TAG = "msgimg";

/* base64 解出来的 JPEG 原始数据；160×90 q0.6 一般 3~5KB，给 16KB 足够 */
#define MSG_JPEG_MAX (16 * 1024)

static uint8_t *s_jpg;

bool MsgImage_LoadBase64Jpeg(const char *b64, size_t len)
{
    if (b64 == NULL || len == 0)
        return false;

    if (s_jpg == NULL)
        s_jpg = (uint8_t *)heap_caps_malloc(MSG_JPEG_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_jpg == NULL) {
        ESP_LOGE(TAG, "JPEG 缓冲分配失败（PSRAM 不足）");
        return false;
    }

    size_t jpg_len = 0;
    int rc = mbedtls_base64_decode(s_jpg, MSG_JPEG_MAX, &jpg_len,
                                   (const unsigned char *)b64, len);
    if (rc != 0 || jpg_len < 64) {
        ESP_LOGW(TAG, "base64 解码失败 rc=%d（输入 %u 字节）", rc, (unsigned)len);
        return false;
    }

    int cap = 0;
    uint8_t *dst = lv_ui_msg_image_back(&cap);
    if (dst == NULL)
        return false;

    jpeg_dec_config_t cfg = {
        .output_type  = JPEG_PIXEL_FORMAT_RGB565_LE,
        .scale        = { .width = 0, .height = 0 },
        .clipper      = { .width = 0, .height = 0 },
        .rotate       = JPEG_ROTATE_0D,
        .block_enable = false,
    };

    jpeg_dec_handle_t dec = NULL;
    if (jpeg_dec_open(&cfg, &dec) != JPEG_ERR_OK || dec == NULL) {
        ESP_LOGE(TAG, "jpeg_dec_open 失败");
        return false;
    }

    jpeg_dec_io_t io;
    memset(&io, 0, sizeof(io));
    jpeg_dec_header_info_t info;
    memset(&info, 0, sizeof(info));
    io.inbuf     = s_jpg;
    io.inbuf_len = (int)jpg_len;

    bool ok = false;
    if (jpeg_dec_parse_header(dec, &io, &info) == JPEG_ERR_OK) {
        if (info.width == LV_MSG_IMG_W && info.height == LV_MSG_IMG_H) {
            io.outbuf = dst;
            if (jpeg_dec_process(dec, &io) == JPEG_ERR_OK && io.out_size == cap)
                ok = true;
            else
                ESP_LOGW(TAG, "jpeg_dec_process 失败（out=%d，应为 %d）", io.out_size, cap);
        } else {
            ESP_LOGW(TAG, "图片尺寸 %ux%u，应为 %dx%d（网页要按这个尺寸压）",
                     info.width, info.height, LV_MSG_IMG_W, LV_MSG_IMG_H);
        }
    } else {
        ESP_LOGW(TAG, "JPEG 头解析失败");
    }

    jpeg_dec_close(dec);
    return ok;
}
