#ifndef PLATFORM_CONFIG_H
#define PLATFORM_CONFIG_H

/* ============================================================================
 *  上云目标（二选一）
 *
 *    0 = OneNET 云平台（原来的生产配置，一点没动）
 *    1 = EMQX 联调（明文 1883、允许匿名、不需要 token）
 *        地址既可以是公网公共 broker.emqx.io，也可以是软件同事电脑上的局域网 EMQX，
 *        只改下面 IOT_EMQX_MQTT_HOST 一行，代码其它地方都不用动。
 *
 *  联调完把这个宏改回 0，整套恢复 OneNET 原样（device_config.h 里的身份也会跟着切）。
 * ============================================================================ */
#define IOT_USE_EMQX_BROKER     1

/* ---- 联调 broker 地址 ----
 * 当前连的是 EMQX 官方公共测试 broker：broker.emqx.io:1883
 *   优点：不用等任何人搭服务，匿名就能连，先把链路跑通。
 *   注意：它是公网共享的，任何人都能订阅 yihu/# 看到数据，
 *        理论上也能往 yihu/watch/ESP32S3Watch/... 发假数据；别发隐私内容，正式答辩别用。
 *
 * 换回局域网（软件同事电脑上的 EMQX）时，把下面这行注释掉、打开再下面那行：
 *   #define IOT_EMQX_MQTT_HOST   "192.168.110.127"
 */
#define IOT_EMQX_MQTT_HOST      "broker.emqx.io"

#define IOT_EMQX_MQTT_PORT      1883

#if IOT_USE_EMQX_BROKER
#  define IOT_MQTT_HOST         IOT_EMQX_MQTT_HOST      /* 联调 broker 地址（公网或局域网） */
#  define IOT_MQTT_PORT         IOT_EMQX_MQTT_PORT      /* 明文 1883 */
#else
#  define IOT_MQTT_HOST         "mqtts.heclouds.com"    /* MQTT 接入域名 */
#  define IOT_MQTT_PORT         1883                    /* 明文端口，与 broker_uri 拼接一致 */
#endif

/* MQTT 身份：云端用 username=产品ID 走 OneNET token；EMQX 匿名，不发 username */
#if IOT_USE_EMQX_BROKER
#  define IOT_MQTT_USERNAME     NULL
#else
#  define IOT_MQTT_USERNAME     IOT_PRODUCT_ID
#endif

/* 远程升级（fuse-ota）接口域名：EMQX 联调模式下用不到，但代码里仍引用，保持原值 */
#define IOT_OTA_API_HOST    "iot-api.heclouds.com"

#endif /* PLATFORM_CONFIG_H */
