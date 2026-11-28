/*
*********************************************************************************************************
*	文 件 名: iot_cloud.h
*	功能说明: WiFi 连接 + 华为云 IoTDA MQTT(S) 属性上报（设备密钥鉴权）
*	数据流: 单片机连接 WiFi → 连接 IoTDA（mqtts 8883）→ 周期性上报物模型属性
*	配置说明: 设备标识码/设备密钥在 iot_cloud.c 顶部配置区，服务 ID 为 watch
*********************************************************************************************************
*/
#ifndef __IOT_CLOUD_H
#define __IOT_CLOUD_H

#include <stdint.h>       /* 上报字段整型 */
#include <stdbool.h>      /* IOT_Cloud_IsConnected 等 */
#include <stddef.h>       /* size_t（槽位读取缓冲长度） */
#include "Inc/health.h"   /* g_health 字段来源 */

/* ------------------ OneNET 设备/产品配置（OTA 也复用） ------------------ */
/* 产品ID / 设备名称：改 main/Inc/device_config.h，别在这里改 */
#include "Inc/device_config.h"
#include "Inc/platform_config.h"   /* OneNET 平台公共地址（MQTT/OTA 域名端口），不用改 */

/* 产品访问密钥（产品 accessKey）已统一移到 device_config.h 的 IOT_PRODUCT_ACCESS_KEY：
 * 换产品时只改那一个文件，这里不再重复定义，避免两处不一致。 */

/* 固件版本号：只在顶层 CMakeLists.txt 的 PROJECT_VER 里改，代码统一用
 * OTA_CurrentVersion()（读 esp_app_desc）取，这里不再保留副本，避免两处不一致。 */

/* 上报数据结构（与 IoTDA 产品模型 watch 服务的属性一一对应） */
typedef struct {
    int     heart_rate;           /* 心率 次/分 */
    int     spo2;                 /* 血氧 % */
    int     systolic_pressure;    /* 收缩压 mmHg */
    int     diastolic_pressure;   /* 舒张压 mmHg */
    int     blood_glucose;        /* 血糖 mg/dL（内部 mmol/L 换算） */
    int     step_count;           /* 步数 */
    int     sleep_minutes;        /* 今日睡眠时长（分钟） */
    int     deep_sleep_minutes;   /* 今日深度睡眠时长（分钟，MPU 姿态判稳累计）。
                                   * 注意：实际是**单独一条 MQTT 报文**发的（mqtt_publish_deep_sleep），
                                   * 不进主报文，避免物模型未登记时把整条上报拖死。 */
    float   body_temp;            /* 体表温度 °C，无效填 0 */
    float   body_humidity;        /* 体表湿度 %，无效填 0 */
    uint8_t battery_percent;      /* 电池电量 0~100 */
} IOT_Report_Data_t;

void IOT_Cloud_Init(void);           /* WiFi STA、SNTP、MQTT 客户端与 iot_report_task */
void IOT_Cloud_Report_Now(void);     /* 手动触发一次属性上报（已连接时） */

/* 上报间隔（秒）：5~300，存 NVS `iotcfg/rep_sec`，改完下一轮生效。
 * 调大能显著省 OneNET 免费额度（默认 5 秒）。 */
int  IOT_GetReportIntervalSec(void);
void IOT_SetReportIntervalSec(int sec);
bool IOT_Cloud_SetVitals(int sbp, int dbp, float blood_sugar_mmol); /* 手动页“上报”：保存血压/血糖并立即上报，之后一直沿用 */
bool IOT_Cloud_IsConnected(void);    /* MQTT 会话已建立 */

/* ------------------ 颐护智联联调：事件上报（模式 B） ------------------
 * 目标 Topic：yihu/watch/{IOT_DEVICE_NAME}/event
 * 只在 platform_config.h 的 IOT_USE_EMQX_BROKER=1 时真正发出，否则是空函数。 */
void IOT_PublishEvent(const char *type, const char *stage,
                      const char *severity, const char *evidence_json);
void IOT_PublishFallEvent(float freefall_g, float impact_g, uint32_t still_ms);

/* ------------------ WiFi 手动配置（5 槽位 + 扫描 + 手动连接） ------------------ */
#define IOT_WIFI_SLOT_MAX  5          /* WiFi 配置槽位数（1~5） */

/* 手动连接的结果（配置页轮询这个，不要用 IOT_Wifi_IsConnected：
 * 已连着 A 时去连 B，IsConnected 一直为真，会把失败也显示成“已连接”） */
typedef enum {
    IOT_WIFI_CONN_IDLE = 0,   /* 还没发起过手动连接 */
    IOT_WIFI_CONN_CONNECTING, /* 正在连目标 AP */
    IOT_WIFI_CONN_OK,         /* 目标 AP 已拿到 IP */
    IOT_WIFI_CONN_FAIL,       /* 失败（原因看 IOT_Wifi_ConnectError） */
} iot_wifi_conn_state_t;

typedef enum {
    IOT_WIFI_ERR_NONE = 0,
    IOT_WIFI_ERR_PASSWORD,   /* 密码错（四次握手超时 / 认证失败） */
    IOT_WIFI_ERR_NO_AP,      /* 没扫到这个 WiFi（名字错 / 信号太弱） */
    IOT_WIFI_ERR_TIMEOUT,    /* 一直没结果 */
    IOT_WIFI_ERR_OTHER,      /* 其它（被踢、路由器拒绝等） */
} iot_wifi_conn_err_t;

void IOT_Wifi_Connect(const char *ssid, const char *pass);  /* 手动连接指定 AP（会自动断开旧 AP） */
bool IOT_Wifi_IsConnected(void);                             /* WiFi 是否已获取 IP */

int  IOT_Wifi_ConnectState(void);   /* 返回 iot_wifi_conn_state_t；超时会在这里判失败 */
int  IOT_Wifi_ConnectError(void);   /* 返回 iot_wifi_conn_err_t，仅 FAIL 时有效 */
void IOT_Wifi_ConnectReset(void);   /* 清成 IDLE（离开配置页时调，避免旧结果残留） */

/* 槽位轮询：第一个有配置的槽位试 2 次（首连 + 重试 1 次），仍失败再依次试后面每个 1 次。
 * 开机自动跑一次；全部失败会置 IOT_Wifi_BootFailed() 并关射频。
 * AutoConnectFrom(prefer)：先试 prefer 号槽位（有配置时），再按 1→5 补齐其余槽位 */
void IOT_Wifi_AutoConnect(void);
void IOT_Wifi_AutoConnectFrom(int prefer_slot);
bool IOT_Wifi_BootFailed(void);        /* 所有槽位都没连上（界面据此弹「未连接 WiFi」） */
void IOT_Wifi_ClearBootFailed(void);   /* 弹窗点“关闭”后清掉这个标志 */

void IOT_Wifi_Enable(bool on);        /* WiFi 总开关：关=断开并停射频，开=启动射频 */
void IOT_Wifi_Disconnect(void);       /* 只断开连接，射频保持开启 */
bool IOT_Wifi_IsEnabled(void);        /* 射频当前是否开启 */

void IOT_Wifi_ScanStart(void);         /* 启动一次异步扫描（esp_wifi） */
bool IOT_Wifi_ScanDone(void);           /* 扫描是否完成 */
int  IOT_Wifi_ScanCount(void);          /* 扫描到的 AP 数量 */
const char *IOT_Wifi_ScanSSID(int idx); /* 第 idx 个 AP 的 SSID（0-based） */

void IOT_Wifi_SaveSlot(int slot, const char *ssid, const char *pass);            /* slot 1..5 写 NVS */
bool IOT_Wifi_LoadSlot(int slot, char *ssid, size_t ssid_len, char *pass, size_t pass_len); /* 读 NVS */

#endif
