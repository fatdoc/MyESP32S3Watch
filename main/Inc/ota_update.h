/*
 * OneNET 远程升级 OTA（增值服务）设备端实现
 *
 * 走的是 fuse-ota 那套设备侧 HTTP 接口（80 口明文，不用 TLS）：
 *   1) POST /fuse-ota/{pid}/{dev}/version                    上报当前版本
 *   2) GET  /fuse-ota/{pid}/{dev}/check?type={1|2}&version=x  检查升级任务
 *   3) GET  /fuse-ota/{pid}/{dev}/{tid}/download             下载升级包
 *   4) POST /fuse-ota/{pid}/{dev}/{tid}/status               上报进度
 * Host 固定 iot-api.heclouds.com。
 *
 * 注意：不要再走 ota.heclouds.com 那套旧接口，它在当前账号下只会返回
 *       errno=4 no effective token，永远查不到任务。
 *
 * 配置：main/Inc/iot_cloud.h 里的 IOT_PRODUCT_ID / IOT_DEVICE_NAME /
 *       IOT_PRODUCT_ACCESS_KEY（产品访问密钥）。
 *       版本号不在这里配，只在顶层 CMakeLists.txt 的 PROJECT_VER 改。
 * 说明：设备端用产品级 Authorization（res=products/{pid}）访问 OTA 接口，
 *       密钥是控制台“产品详情 → 访问密钥”，不是 MQTT 的设备密钥。
 */
#ifndef __OTA_UPDATE_H
#define __OTA_UPDATE_H

#include <stdbool.h>
#include <stdint.h>

/* 检查版本状态（UI 轮询） */
typedef enum {
    OTA_CHECK_IDLE = 0,      /* 空闲 */
    OTA_CHECK_RUNNING,       /* 正在检查 */
    OTA_CHECK_AVAILABLE,     /* 发现新版本 */
    OTA_CHECK_UP_TO_DATE,    /* 已是最新 */
    OTA_CHECK_FAILED,        /* 检查失败 */
} ota_check_state_t;

/* 下载/升级状态（UI 轮询） */
typedef enum {
    OTA_UPGRADE_IDLE = 0,
    OTA_UPGRADE_RUNNING,     /* 下载并写入 Flash 中 */
    OTA_UPGRADE_DONE,        /* 写入完成，即将重启 */
    OTA_UPGRADE_FAILED,
} ota_upgrade_state_t;

void OTA_Init(void);                     /* 开机调用：新固件标记有效、打印版本 */
const char *OTA_CurrentVersion(void);    /* 当前固件版本（来自 esp_app_desc） */

/* ---- 检查版本 ---- */
ota_check_state_t OTA_CheckState(void);
const char *OTA_CheckTargetVersion(void);  /* 云端目标版本 */
int         OTA_CheckSize(void);           /* 升级包大小（字节） */
const char *OTA_CheckError(void);          /* 失败原因（中文，可直接上屏） */
bool OTA_CheckAsync(void);                 /* 启动后台检查（需要 WiFi 已连接） */
void OTA_CheckReset(void);                 /* UI 处理完结果后复位为空闲 */

/* ---- 下载升级 ---- */
ota_upgrade_state_t OTA_UpgradeState(void);
int         OTA_UpgradeProgress(void);     /* 0~100 */
const char *OTA_UpgradeError(void);
bool OTA_StartUpgradeAsync(void);          /* 使用上次检查到的升级包 */
void OTA_UpgradeReset(void);

#endif /* __OTA_UPDATE_H */
