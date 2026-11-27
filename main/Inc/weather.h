#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 天气（7 天预报，数据来自 open-meteo，不需要 API Key）
 *
 * 数据流：
 *   网页 / 手表点刷新 → Weather_Refresh() → 后台任务 HTTP GET
 *   → cJSON 解析 daily.weathercode / temperature_2m_max / temperature_2m_min
 *   → 存 NVS（掉电保留）+ RAM 快照 → 天气页 500ms 轮询版本号重画
 *
 * 经纬度：默认上海（31.23, 121.47），手机网页「天气」卡片里填了存 NVS（wx/loc）。
 * 走的是手表已经连着的那个 WiFi（iot_cloud 的 STA），不会自己开关射频。
 *
 * 图标：weather_icons.c（10 张 100x100，黑底），只能放在深色背景上。
 */

#define WX_DAYS       7      /* 预报天数 */
#define WX_ICON_COUNT 10     /* 图标张数（weather_icons.c） */

/* 一天的数据 */
typedef struct {
    char  date[6];   /* "11/03"（月份/日期，和参考工程一致） */
    int   code;      /* WMO 天气代码 */
    float tmax;      /* 最高温 ℃ */
    float tmin;      /* 最低温 ℃ */
} wx_day_t;

/* 当前状态（UI 用来显示提示文字） */
typedef enum {
    WX_IDLE = 0,      /* 没数据，也没在拉 */
    WX_FETCHING,      /* 正在拉 */
    WX_OK,            /* 有数据 */
    WX_ERR_NO_WIFI,   /* WiFi 没连上 */
    WX_ERR_HTTP,      /* 请求失败 / 状态码不是 200 */
    WX_ERR_PARSE,     /* JSON 解析失败 */
} wx_state_t;

void Weather_Init(void);                 /* 读 NVS 缓存与经纬度（开机调一次） */

/* ---- 经纬度 ---- */
void Weather_GetLocation(float *lat, float *lon);
void Weather_SetLocation(float lat, float lon);   /* 存 NVS 并立刻刷新一次 */

/* ---- 城市名（网页按经纬度反查后下发，手表只负责显示，自己不做地理编码） ----
 * 存 NVS wx/city，UTF-8，最长 32 字节；空字符串 = 没设置，天气页只显示更新时间。 */
#define WX_CITY_MAX 32
void Weather_GetCity(char *out, size_t len);
void Weather_SetCity(const char *city);

/* ---- 数据 ---- */
int      Weather_GetDays(wx_day_t *out, int max);  /* 返回实际天数，0=没有数据 */
uint32_t Weather_UpdatedAt(void);                  /* 上次拉取成功的 epoch 秒 */
uint32_t Weather_Version(void);                    /* 数据/状态每变一次 +1，UI 靠它判断要不要重画 */
wx_state_t Weather_State(void);

/* ---- 刷新 ---- */
void Weather_Refresh(bool force);   /* force=false 时 30 分钟内不重复请求；任务在后台跑，不阻塞 UI */
bool Weather_IsFetching(void);

/* ---- 文案 / 图标 ---- */
const char *Weather_CodeText(int code);   /* WMO 代码 → 中文（晴 / 多云 / 小雨…） */
int         Weather_CodeIcon(int code);   /* WMO 代码 → weather_img_dsc[] 下标 */
