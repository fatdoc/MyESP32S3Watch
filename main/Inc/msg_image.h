#pragma once

#include <stdbool.h>
#include <stddef.h>

/* 消息图片：云平台下发的是 base64 的 JPEG（160×90），这里解码成 RGB565
 * 写进界面的后台缓冲（lv_ui_msg_image_back）。
 *
 * 为什么用 JPEG 而不是裸 RGB565：
 *   裸 160×90 RGB565 = 28800 字节，base64 后 38400 字符，作为物模型字符串属性太大；
 *   JPEG（q0.6）一般 3~5KB，base64 后 4~7KB，还能接受。
 *
 * 返回 true 表示解码成功、后台缓冲已填好，可以调 lv_ui_show_message_image()。
 */
bool MsgImage_LoadBase64Jpeg(const char *b64, size_t len);
