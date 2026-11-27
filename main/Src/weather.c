/*
 * 天气：open-meteo 7 天预报（移植自 Watch-Player_IDF-main/main/ui/menu/ui_manager.cpp）
 *
 * 和参考工程的差别只有三处：
 *   1) 参考工程自己开/关 WiFi；这里直接用 iot_cloud 已经连着的 STA，不碰射频；
 *   2) 参考工程用 Arduino 的 HTTPClient + ArduinoJson；这里用 esp_http_client + cJSON；
 *   3) 参考工程把 7 天数据写 Preferences；这里写 NVS 的一个 blob（读写都是一次操作）。
 *
 * 请求的是（lat/lon 来自 NVS，默认上海）：
 *   http://api.open-meteo.com/v1/forecast?latitude=..&longitude=..
 *       &daily=weathercode,temperature_2m_max,temperature_2m_min
 *       &timezone=Asia/Shanghai&forecast_days=7
 *
 * 这个接口不要 API Key，返回的 daily.time 是本地日期（已经按时区换算过）。
 */

#include "Inc/weather.h"
#include "Inc/iot_cloud.h"        /* IOT_Wifi_IsConnected */

#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "wx";

#define WX_NVS_NS        "wx"
#define WX_CACHE_MAGIC   0x57583031u    /* "WX01" */
#define WX_STALE_SEC     (30 * 60)      /* 缓存超过 30 分钟就在打开页面时自动刷新 */
#define WX_HTTP_BUF      4096           /* open-meteo 7 天响应约 0.8KB，给足余量 */

/* NVS 里的缓存格式：温度按 0.1℃ 存整数，避免 blob 里塞 float 的端序问题 */
typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t updated;        /* 拉取成功的 epoch 秒（没校时的时候是 0） */
    uint8_t  n;              /* 有效天数 */
    uint8_t  rsv[3];
    struct __attribute__((packed)) {
        char    date[6];     /* "11/03" */
        int16_t code;        /* WMO */
        int16_t tmax10;      /* 最高温 ×10 */
        int16_t tmin10;      /* 最低温 ×10 */
    } day[WX_DAYS];
} wx_cache_t;

static wx_cache_t        s_cache;                  /* RAM 快照（和 NVS 同构） */
static float             s_lat = 31.23f;           /* 默认上海，和参考工程一致 */
static float             s_lon = 121.47f;
static char              s_city[WX_CITY_MAX];      /* 网页反查后下发的城市名，UTF-8 */
static wx_state_t        s_state = WX_IDLE;
static volatile bool     s_fetching;
static volatile uint32_t s_version = 1;            /* UI 轮询这个值判断要不要重画 */
static SemaphoreHandle_t s_lock;

static void wx_lock(void)
{
    if (s_lock != NULL)
        xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void wx_unlock(void)
{
    if (s_lock != NULL)
        xSemaphoreGive(s_lock);
}

/* 状态/数据变了就 +1，天气页的 500ms 定时器靠它决定重画 */
static void wx_bump_locked(void)
{
    s_version++;
}

/* ---------------- NVS ---------------- */

static void wx_load_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open(WX_NVS_NS, NVS_READONLY, &h) != ESP_OK)
        return;                            /* 第一次开机会走到这里，用默认值 */

    float loc[2] = { s_lat, s_lon };
    size_t len = sizeof(loc);
    if (nvs_get_blob(h, "loc", loc, &len) == ESP_OK && len == sizeof(loc)) {
        if (loc[0] >= -90.0f && loc[0] <= 90.0f && loc[1] >= -180.0f && loc[1] <= 180.0f) {
            s_lat = loc[0];
            s_lon = loc[1];
        }
    }

    wx_cache_t c;
    len = sizeof(c);
    if (nvs_get_blob(h, "cache", &c, &len) == ESP_OK && len == sizeof(c) &&
        c.magic == WX_CACHE_MAGIC && c.n > 0 && c.n <= WX_DAYS) {
        s_cache = c;
    }

    size_t clen = sizeof(s_city);
    if (nvs_get_str(h, "city", s_city, &clen) != ESP_OK)
        s_city[0] = '\0';
    nvs_close(h);
}

static void wx_save_cache(const wx_cache_t *c)
{
    nvs_handle_t h;
    if (nvs_open(WX_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "NVS 打不开，天气只在本次开机有效");
        return;
    }
    nvs_set_blob(h, "cache", c, sizeof(*c));
    nvs_commit(h);
    nvs_close(h);
}

static void wx_save_loc(void)
{
    nvs_handle_t h;
    if (nvs_open(WX_NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return;
    float loc[2] = { s_lat, s_lon };
    nvs_set_blob(h, "loc", loc, sizeof(loc));
    nvs_commit(h);
    nvs_close(h);
}

/* ---------------- 天气代码 → 文案 / 图标 ---------------- */

const char *Weather_CodeText(int code)
{
    switch (code) {
    case 0:  return "晴";
    case 1:  return "大部晴";
    case 2:  return "多云";
    case 3:  return "阴";
    case 45: case 48: return "雾";
    case 51: case 53: case 55: return "毛毛雨";
    case 56: case 57: return "冻雨";
    case 61: return "小雨";
    case 63: return "中雨";
    case 65: return "大雨";
    case 66: case 67: return "冻雨";
    case 71: return "小雪";
    case 73: return "中雪";
    case 75: return "大雪";
    case 77: return "雪粒";
    case 80: case 81: return "阵雨";
    case 82: return "强阵雨";
    case 85: return "阵雪";
    case 86: return "强阵雪";
    case 95: return "雷暴";
    case 96: case 99: return "雷暴冰雹";
    default: return "未知";
    }
}

/* 图标下标（weather_icons.c）：
 * 0 雪 1 雷阵雨 2 雾 3 风 4 夜间多云 5 夜间晴 6 晴 7 阴 8 雨 9 多云 */
int Weather_CodeIcon(int code)
{
    if (code == 0 || code == 1) return 6;                    /* 晴 */
    if (code == 2) return 9;                                 /* 多云 */
    if (code == 3) return 7;                                 /* 阴 */
    if (code == 45 || code == 48) return 2;                  /* 雾 */
    if ((code >= 51 && code <= 57) ||
        (code >= 61 && code <= 67) ||
        (code >= 80 && code <= 82)) return 8;                /* 雨 */
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return 0;  /* 雪 */
    if (code >= 95 && code <= 99) return 1;                  /* 雷 */
    return 9;
}

/* ---------------- HTTP 拉取 ---------------- */

static void wx_set_state(wx_state_t st, bool bump)
{
    wx_lock();
    s_state = st;
    if (bump)
        wx_bump_locked();
    wx_unlock();
}

/* "2026-11-03" → "11/03" */
static bool wx_parse_date(const char *s, char out[6])
{
    int y = 0, m = 0, d = 0;
    if (s == NULL || sscanf(s, "%d-%d-%d", &y, &m, &d) != 3)
        return false;
    if (m < 1 || m > 12 || d < 1 || d > 31)
        return false;
    snprintf(out, 6, "%02d/%02d", m, d);
    return true;
}

static int16_t wx_to_t10(const cJSON *it)
{
    if (it == NULL || !cJSON_IsNumber(it))
        return 0;
    float v = (float)it->valuedouble;
    return (int16_t)(v >= 0 ? v * 10.0f + 0.5f : v * 10.0f - 0.5f);
}

/* 解析 open-meteo 的 daily 段；成功返回天数 */
static int wx_parse_json(const char *json, wx_cache_t *out)
{
    cJSON *root = cJSON_Parse(json);
    if (root == NULL) {
        ESP_LOGW(TAG, "JSON 解析失败");
        return 0;
    }

    cJSON *daily = cJSON_GetObjectItem(root, "daily");
    cJSON *a_time = cJSON_GetObjectItem(daily, "time");
    cJSON *a_code = cJSON_GetObjectItem(daily, "weathercode");
    cJSON *a_max  = cJSON_GetObjectItem(daily, "temperature_2m_max");
    cJSON *a_min  = cJSON_GetObjectItem(daily, "temperature_2m_min");

    if (!cJSON_IsArray(a_time) || !cJSON_IsArray(a_code) ||
        !cJSON_IsArray(a_max) || !cJSON_IsArray(a_min)) {
        ESP_LOGW(TAG, "daily 字段缺失（可能返回了错误信息）");
        cJSON_Delete(root);
        return 0;
    }

    int n = cJSON_GetArraySize(a_time);
    if (n > WX_DAYS)
        n = WX_DAYS;

    memset(out, 0, sizeof(*out));
    out->magic = WX_CACHE_MAGIC;

    int keep = 0;
    for (int i = 0; i < n; i++) {
        char date[6];
        if (!wx_parse_date(cJSON_GetStringValue(cJSON_GetArrayItem(a_time, i)), date))
            continue;
        cJSON *ci = cJSON_GetArrayItem(a_code, i);
        memcpy(out->day[keep].date, date, sizeof(date));
        out->day[keep].code   = (int16_t)(cJSON_IsNumber(ci) ? ci->valueint : 0);
        out->day[keep].tmax10 = wx_to_t10(cJSON_GetArrayItem(a_max, i));
        out->day[keep].tmin10 = wx_to_t10(cJSON_GetArrayItem(a_min, i));
        keep++;
    }

    cJSON_Delete(root);
    if (keep == 0) {
        ESP_LOGW(TAG, "daily 里没有可用日期");
        return 0;
    }
    out->n = (uint8_t)keep;
    return keep;
}

static void wx_fetch_task(void *arg)
{
    (void)arg;

    char url[256];
    wx_lock();
    float lat = s_lat, lon = s_lon;
    wx_unlock();

    /* 注意 %%2F：snprintf 里 "%2F" 会被当成格式符 */
    snprintf(url, sizeof(url),
             "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&daily=weathercode,temperature_2m_max,temperature_2m_min"
             "&timezone=Asia%%2FShanghai&forecast_days=%d",
             lat, lon, WX_DAYS);
    ESP_LOGI(TAG, "请求天气：%.4f, %.4f", lat, lon);

    char *buf = (char *)malloc(WX_HTTP_BUF);
    if (buf == NULL) {
        ESP_LOGE(TAG, "内存不足");
        wx_set_state(WX_ERR_HTTP, true);
        s_fetching = false;
        vTaskDelete(NULL);
        return;
    }

    bool ok = false;
    int total = 0;

    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 10000,
        .buffer_size = 1024,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli != NULL) {
        esp_http_client_set_header(cli, "User-Agent", "ESP32-Watch/1.0");

        if (esp_http_client_open(cli, 0) == ESP_OK) {
            esp_http_client_fetch_headers(cli);
            int status = esp_http_client_get_status_code(cli);

            if (status == 200) {
                while (total < WX_HTTP_BUF - 1) {
                    int r = esp_http_client_read(cli, buf + total, WX_HTTP_BUF - 1 - total);
                    if (r <= 0)
                        break;
                    total += r;
                }
                buf[total] = '\0';
                ok = (total > 0);
            } else {
                ESP_LOGW(TAG, "HTTP 状态码 %d", status);
            }
            esp_http_client_close(cli);
        } else {
            ESP_LOGW(TAG, "连不上 api.open-meteo.com");
        }
        esp_http_client_cleanup(cli);
    }

    if (ok) {
        wx_cache_t parsed;
        int n = wx_parse_json(buf, &parsed);
        if (n > 0) {
            time_t now = time(NULL);
            parsed.updated = (now > 1600000000) ? (uint32_t)now : 0;

            wx_lock();
            s_cache = parsed;
            s_state = WX_OK;
            wx_bump_locked();
            wx_cache_t snapshot = s_cache;
            wx_unlock();

            /* 写 NVS 放在锁外面：Flash 操作要几十毫秒，别卡住 UI 线程的读数 */
            wx_save_cache(&snapshot);

            ESP_LOGI(TAG, "天气更新成功：%d 天，%s %.1f/%.1f℃", n,
                     parsed.day[0].date, parsed.day[0].tmax10 / 10.0f, parsed.day[0].tmin10 / 10.0f);
        } else {
            wx_set_state(WX_ERR_PARSE, true);
        }
    } else {
        wx_set_state(WX_ERR_HTTP, true);
    }

    free(buf);
    s_fetching = false;
    vTaskDelete(NULL);
}

/* ---------------- 对外接口 ---------------- */

void Weather_Init(void)
{
    if (s_lock == NULL)
        s_lock = xSemaphoreCreateMutex();

    wx_lock();
    s_cache.magic = 0;
    s_cache.n = 0;
    wx_load_nvs();
    s_state = (s_cache.magic == WX_CACHE_MAGIC && s_cache.n > 0) ? WX_OK : WX_IDLE;
    wx_bump_locked();
    wx_unlock();

    ESP_LOGI(TAG, "初始化：位置 %.4f, %.4f，缓存 %d 天", s_lat, s_lon, s_cache.n);
}

void Weather_GetLocation(float *lat, float *lon)
{
    wx_lock();
    if (lat) *lat = s_lat;
    if (lon) *lon = s_lon;
    wx_unlock();
}

void Weather_SetLocation(float lat, float lon)
{
    if (lat < -90.0f || lat > 90.0f || lon < -180.0f || lon > 180.0f) {
        ESP_LOGW(TAG, "经纬度越界：%.4f, %.4f", lat, lon);
        return;
    }

    wx_lock();
    s_lat = lat;
    s_lon = lon;
    wx_save_loc();
    wx_unlock();

    ESP_LOGI(TAG, "位置改为 %.4f, %.4f，马上刷新", lat, lon);
    Weather_Refresh(true);
}

/* ---- 城市名：网页反查好再下发，手表只存/显示，不自己做地理编码 ---- */

void Weather_GetCity(char *out, size_t len)
{
    if (out == NULL || len == 0)
        return;
    wx_lock();
    snprintf(out, len, "%s", s_city);
    wx_unlock();
}

void Weather_SetCity(const char *city)
{
    char tmp[WX_CITY_MAX] = "";

    if (city != NULL) {
        size_t j = 0;
        bool cut = false;
        for (const char *p = city; *p != '\0'; p++) {
            unsigned char ch = (unsigned char)*p;
            if (ch < 0x20 || ch == '"' || ch == '\\')
                continue;                     /* 去掉控制字符/引号，别把 /weather 的 JSON 弄坏 */
            if (j >= sizeof(tmp) - 1) {
                cut = true;
                break;
            }
            tmp[j++] = (char)ch;
        }
        tmp[j] = '\0';

        if (cut) {
            /* 截断点可能落在多字节字符中间：退回完整的 UTF-8 边界 */
            while (j > 0 && ((unsigned char)tmp[j - 1] & 0xC0) == 0x80)
                j--;
            if (j > 0 && ((unsigned char)tmp[j - 1] & 0x80))
                j--;
            tmp[j] = '\0';
        }
        while (j > 0 && tmp[j - 1] == ' ')
            tmp[--j] = '\0';
    }

    wx_lock();
    bool same = (strcmp(tmp, s_city) == 0);
    if (!same)
        snprintf(s_city, sizeof(s_city), "%s", tmp);
    wx_unlock();

    if (same)
        return;

    nvs_handle_t h;
    if (nvs_open(WX_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "city", tmp);
        nvs_commit(h);
        nvs_close(h);
    }

    wx_lock();
    wx_bump_locked();
    wx_unlock();
    ESP_LOGI(TAG, "城市：%s", tmp[0] ? tmp : "（未设置）");
}

int Weather_GetDays(wx_day_t *out, int max)
{
    if (out == NULL || max <= 0)
        return 0;

    wx_lock();
    int n = s_cache.n;
    if (n > max)
        n = max;
    if (s_cache.magic != WX_CACHE_MAGIC)
        n = 0;
    for (int i = 0; i < n; i++) {
        memcpy(out[i].date, s_cache.day[i].date, sizeof(out[i].date));
        out[i].code = s_cache.day[i].code;
        out[i].tmax = s_cache.day[i].tmax10 / 10.0f;
        out[i].tmin = s_cache.day[i].tmin10 / 10.0f;
    }
    wx_unlock();
    return n;
}

uint32_t Weather_UpdatedAt(void)
{
    wx_lock();
    uint32_t t = s_cache.updated;
    wx_unlock();
    return t;
}

uint32_t Weather_Version(void) { return s_version; }

wx_state_t Weather_State(void)
{
    wx_lock();
    wx_state_t st = s_state;
    wx_unlock();
    return st;
}

bool Weather_IsFetching(void) { return s_fetching; }

void Weather_Refresh(bool force)
{
    if (s_fetching)
        return;                        /* 已经在拉了 */

    if (!force) {
        wx_lock();
        bool fresh = (s_state == WX_OK) && s_cache.updated != 0;
        time_t now = time(NULL);
        if (fresh && now > 1600000000)
            fresh = ((uint32_t)now - s_cache.updated) < WX_STALE_SEC;
        else if (fresh)
            fresh = false;             /* 没校时，判断不了新旧，干脆拉一次 */
        wx_unlock();
        if (fresh)
            return;
    }

    if (!IOT_Wifi_IsConnected()) {
        ESP_LOGW(TAG, "WiFi 没连上，先不拉天气");
        wx_set_state(WX_ERR_NO_WIFI, true);
        return;
    }

    s_fetching = true;
    wx_set_state(WX_FETCHING, true);

    if (xTaskCreate(wx_fetch_task, "wx_fetch", 8192, NULL, 3, NULL) != pdPASS) {
        s_fetching = false;
        wx_set_state(WX_ERR_HTTP, true);
        ESP_LOGE(TAG, "天气任务创建失败");
    }
}
