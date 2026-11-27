#ifndef PLATFORM_CONFIG_H
#define PLATFORM_CONFIG_H

/* ============================================================================
 *  OneNET 平台公共地址 —— 所有账号、所有产品通用，正常不需要改。
 *
 *  真正要填的东西在 device_config.h：
 *    A 段 产品 ID / 产品 accessKey（换产品、换账号才改）
 *    B 段 设备名称 / 设备密钥（换表才改）
 *
 *  只有平台改域名（极少见）时才动这个文件。
 * ============================================================================ */

/* ============================================================================
 *  MQTT 接入模式切换（《颐护智联》局域网 EMQX vs 原 OneNET 云平台）
 *
 *  IOT_USE_LOCAL_EMQX = 1 ：连局域网本地 EMQX（推荐，比赛/学生电脑部署用）
 *    - 只需把下方 IOT_LOCAL_MQTT_HOST 改成电脑的局域网 IP
 *    - 自动跳过 SNTP 60秒阻塞与 OneNET token 签名，支持 LWT 遗嘱离线与跌倒事件上报
 *  IOT_USE_LOCAL_EMQX = 0 ：还原原 OneNET 公网接入
 * ============================================================================ */
#define IOT_USE_LOCAL_EMQX  1

#if IOT_USE_LOCAL_EMQX
#define IOT_MQTT_HOST       "broker.emqx.io"         /* EMQX MQTT Broker 地址（联调公共库 / 学生电脑部署时改局域网 IP） */
#define IOT_MQTT_PORT       1883                     /* EMQX 明文 MQTT 端口 */
#else
#define IOT_MQTT_HOST       "mqtts.heclouds.com"     /* OneNET MQTT 接入域名 */
#define IOT_MQTT_PORT       1883                     /* 明文端口，与 broker_uri 拼接一致 */
#endif

#define IOT_OTA_API_HOST    "iot-api.heclouds.com"   /* 远程升级（fuse-ota）接口域名 */

#endif /* PLATFORM_CONFIG_H */
