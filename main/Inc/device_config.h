#ifndef DEVICE_CONFIG_H
#define DEVICE_CONFIG_H

#include "platform_config.h"   /* IOT_USE_EMQX_BROKER：决定下面用哪一套身份 */

/* ============================================================================
 *  需要手填的配置，全部集中在这个文件，其它源文件都不用改。
 *
 *    A 段：换产品 / 换 OneNET 账号才改（同一个产品下所有表共用）
 *    B 段：换手表 / 加设备才改（每块表一组，烧哪块开哪块）
 *
 *  不用改的运行期配置（WiFi、阈值、天气、上报间隔）见项目根目录 README.md
 *  平台公共地址（MQTT / OTA 域名端口）见 platform_config.h
 * ============================================================================ */

#if IOT_USE_EMQX_BROKER
/* ======================= 联调模式：局域网 EMQX（匿名） =======================
 * 这套值只用来拼 Topic 和 clientId，鉴权本身是匿名的，随便填也行，但有三条要注意：
 *   1. IOT_PRODUCT_ID 会直接进 Topic，只能是英文/数字，别带中文和空格：
 *        $sys/watch/ESP32S3Watch/thing/property/post
 *   2. IOT_DEVICE_NAME 就是后端看到的 dev_id，要和软件同事对齐（默认 ESP32S3Watch）
 *   3. IOT_DEVICE_KEY 必须是**合法 Base64**，哪怕只是占位：
 *      iot_cloud.c 用 mbedtls_base64_decode 解它，空串会解码失败 → token 生成失败 → 不连。
 *      "MTIzNDU2Nzg=" 就是明文的 "12345678"，联调用足够了。
 * --------------------------------------------------------------------------- */
#define IOT_PRODUCT_ID          "watch"
#define IOT_PRODUCT_ACCESS_KEY  "local"                 /* 联调不校验，OTA 用不到 */
#define IOT_DEVICE_NAME         "ESP32S3Watch"
#define IOT_DEVICE_KEY          "MTIzNDU2Nzg="

#else
/* ========================= 生产模式：OneNET 云平台 ========================= */

/* ============================== A 段：产品级 ============================== */
/* 换产品 / 换账号时，改下面 2 个值：
 *   产品 ID        —— 产品列表里那一列
 *   产品 accessKey —— 产品信息页里的「访问密钥」，OTA 升级用（不是设备密钥） */
#define IOT_PRODUCT_ID          ""
#define IOT_PRODUCT_ACCESS_KEY  ""

/* ============================== B 段：设备级 ============================== */
/* 每块表只有这两个值不同：
 *   设备名称 —— 设备列表里的名字（也是 MQTT clientId、OTA 路径的一段）
 *   设备密钥 —— 设备详情页里的那串长字符（MQTT 鉴权用，不是产品 accessKey）
 * 烧哪块表就只留哪一组生效，其余注释掉。 */

/* ---- 表 1 ---- */
#define IOT_DEVICE_NAME         ""
#define IOT_DEVICE_KEY          ""

/* ---- 表 2 ---- */
// #define IOT_DEVICE_NAME      "ESP32S3Watch1"
// #define IOT_DEVICE_KEY       "在这里填这块表的设备密钥"

/* ---- 表 3：复制上面一组，改成新表的名称和密钥 ---- */
// #define IOT_DEVICE_NAME      "ESP32S3Watch2"
// #define IOT_DEVICE_KEY       "这里填这块表的设备密钥"

#endif /* IOT_USE_EMQX_BROKER */

#endif /* DEVICE_CONFIG_H */
