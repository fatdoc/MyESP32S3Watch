/*
 * 慢性病智能预警与数据追踪系统 - 可穿戴端上云模块
 *
 * 职责
 * - 连接 WiFi（STA 模式）
 * - 按华为云 IoTDA“设备密钥”鉴权规范生成 MQTT 连接参数（clientId/username/password）
 * - 建立 MQTTS（8883 + TLS）连接后，周期性上报物模型属性到
 *   $oc/devices/{device_id}/sys/properties/report
 *
 * 线程模型（FreeRTOS）
 * - IOT_Cloud_Init()：初始化网络栈与 WiFi，并创建 iot_report_task 上报任务
 * - iot_report_task：等待 WiFi 获取 IP → 建立 MQTT → 循环采集/组包/发布（默认 5 秒一次）
 *
 * 注意
 * - 设备标识码/设备密钥硬编码在下方配置区，仅用于 Demo/联调；投产请改 NVS 或配网下发。
 * - 服务端证书用 ESP-IDF 内置根证书包校验（IoTDA 证书链到 GlobalSign Root CA - R3）。
 */
#include "Inc/iot_cloud.h"       /* IOT_Report_Data_t、对外 API */
#include "Inc/health.h"          /* g_health 组包 */
#include "Inc/max30102.h"       /* 绿光电流 green_drive */
#include "Inc/lv_ui.h"           /* 今日睡眠时长（睡眠页记录） */
#include "Inc/sleep_stage.h"     /* 深睡累计（MPU 姿态判稳） */
#include "Inc/battery.h"         /* 电量百分比 */
#include "Inc/buzzer.h"          /* g_thresholds / Alert_Save：云端阈值下发用 */
#include "Inc/rtc_rx8130.h"      /* 校时成功后把系统时间回写外部 RTC */
#include "Inc/ota_update.h"      /* OTA：收到平台 ota/inform 通知后触发检查 */
#include "Inc/wallpaper.h"       /* 首页壁纸/字色：网页下发的指令在这里落地 */
#include "Inc/web_up.h"          /* 手表自带的上传网页（手机浏览器换壁纸） */
#include "Inc/msg_image.h"       /* 消息图片：base64 JPEG → RGB565 */

#include "esp_wifi.h"            /* STA 连接 / 扫描 */
#include "esp_wifi_types.h"      /* wifi_scan_config_t、wifi_ap_record_t */
#include "esp_event.h"           /* 事件注册 */
#include "esp_netif.h"           /* 默认 STA netif */
#include "esp_log.h"             /* ESP_LOGI/E、TAG */
#include "mqtt_client.h"         /* esp_mqtt_client_* */
#include "mbedtls/md.h"          /* HMAC-SHA1 生成 OneNET token */
#include "mbedtls/base64.h"      /* 设备密钥 base64 解码 / 签名 base64 编码 */
#include "cJSON.h"               /* 解析云端下发的属性设置（阈值） */
#include "freertos/FreeRTOS.h"   /* TickType_t、portMAX_DELAY 等 */
#include "freertos/task.h"       /* xTaskCreate、vTaskDelay */
#include "freertos/event_groups.h" /* WiFi 就绪位 */
#include "esp_sntp.h"            /* 获 IP 后对时 */
#include "nvs.h"                 /* WiFi 槽位 NVS 存储 */
#include <string.h>              /* strncpy、snprintf 缓冲 */
#include <stdio.h>               /* snprintf */
#include <time.h>                /* tzset 配合 TZ */
#include <sys/time.h>            /* gettimeofday：断网缓存的时间戳 */
#include "freertos/semphr.h"     /* 缓存队列互斥 */

static const char *TAG = "iot_cloud"; // 日志标签，统一用于 ESP_LOG 打印

/* --------------------- 配置区：中国移动 OneNET（设备管理服务 / OneJson 物模型） --------------------- */
/*
 * 产品ID / 设备名称 / OTA 相关配置已统一放到 Inc/iot_cloud.h：
 *   clientId = 设备名称
 *   username = 产品ID
 *   password = 设备鉴权信息（固定的那串，不会过期）
 *
 * 上报/下发 Topic 都带产品ID + 设备名：
 *   $sys/{产品ID}/{设备名}/thing/property/post     属性上报
 *   $sys/{产品ID}/{设备名}/thing/property/set      平台/网页设置属性
 *   $sys/{产品ID}/{设备名}/thing/property/set_reply 设置应答
 */
/* IOT_DEVICE_KEY 已移到 main/Inc/device_config.h（每块表一个，换表时在那里改） */

/* 普通 MQTT（1883）即可，不需要证书；弱网/公网环境可改 8883 + TLS */
#define IOT_SERVER          IOT_MQTT_HOST   /* 域名统一在 device_config.h 配置 */
#define IOT_SERVER_PORT     IOT_MQTT_PORT

#define IOT_TOPIC_POST      "$sys/" IOT_PRODUCT_ID "/" IOT_DEVICE_NAME "/thing/property/post"
#define IOT_TOPIC_SET       "$sys/" IOT_PRODUCT_ID "/" IOT_DEVICE_NAME "/thing/property/set"
#define IOT_TOPIC_SET_REPLY "$sys/" IOT_PRODUCT_ID "/" IOT_DEVICE_NAME "/thing/property/set_reply"
#define IOT_TOPIC_POST_REPLY "$sys/" IOT_PRODUCT_ID "/" IOT_DEVICE_NAME "/thing/property/post/reply"
/* OTA 通知：平台在创建升级任务后向 inform 下发通知，设备必须在 20 秒内回 reply */
#define IOT_TOPIC_OTA_INFORM       "$sys/" IOT_PRODUCT_ID "/" IOT_DEVICE_NAME "/ota/inform"
#define IOT_TOPIC_OTA_INFORM_REPLY "$sys/" IOT_PRODUCT_ID "/" IOT_DEVICE_NAME "/ota/inform_reply"

/* ---- 颐护智联联调 Topic（模式 B）：在线状态 / 疑似跌倒等事件 ----
 * 只在 IOT_USE_EMQX_BROKER=1 时使用；模式 A（$sys/... 体征上报）仍然走上面的 Topic，
 * 后端兼容模式 A，所以体征上报一行都不用改。 */
#define IOT_TOPIC_LOCAL_STATUS     "yihu/status/" IOT_DEVICE_NAME
#define IOT_TOPIC_LOCAL_EVENT      "yihu/watch/" IOT_DEVICE_NAME "/event"
#define IOT_REPORT_INTERVAL_MS  5000   /* 属性上报间隔默认值 ms；实际用 s_report_interval_ms */
#define IOT_REPORT_SEC_MIN      5      /* 可配范围：5~300 秒（省 OneNET 额度就调大） */
#define IOT_REPORT_SEC_MAX      300
#define IOT_CFG_NS              "iotcfg"
#define IOT_CFG_KEY_REP_SEC     "rep_sec"

/* 运行中的上报间隔：配置页/网页改完下一轮立即生效，存 NVS 掉电保留 */
static volatile uint32_t s_report_interval_ms = IOT_REPORT_INTERVAL_MS;

/* ------------------------------ 运行时状态 ------------------------------ */
/* WiFi 连接状态：用事件位通知“已获取 IP / 可进行后续网络操作” */
static EventGroupHandle_t s_wifi_event_group; // WiFi 事件组句柄
#define WIFI_CONNECTED_BIT  BIT0 // WiFi 已获取 IP（真实联网状态，用于首页图标）
#define WIFI_WAIT_DONE_BIT  BIT1 // WiFi 等待流程已结束（成功或失败），让上报任务不再卡住

static int s_wifi_retry_count = 0; // WiFi 当前重连次数
#define WIFI_MAX_RETRY  10   /* STA 断线重连次数上限；室外弱网可酌情调大 */

/* MQTT 客户端状态：仅用一个布尔值表示“已完成 CONNECT” */
static esp_mqtt_client_handle_t s_mqtt_client = NULL; // MQTT 客户端实例
static volatile bool s_mqtt_connected = false; // MQTT 连接状态标志
static TaskHandle_t s_report_task_h = NULL; // 上报任务句柄：云端改阈值后立即唤醒回传
static char s_prop_resp_id[40];     /* 待回复的属性设置消息 id（OneNET 要求原样带回） */
static volatile bool s_prop_resp_pending = false; // 是否有属性设置待回复

/* “患者身体指标”页手动“上报”的血压/血糖：保存后一直沿用，直到下一次手动上报。
 * 单独存放，避免切换到测量页时 Health_Reset() 把这两个值清零。 */
static volatile bool  s_manual_valid = false; // 是否已手动上报过血压
static volatile int   s_manual_sbp = 0;       // 收缩压 mmHg
static volatile int   s_manual_dbp = 0;       // 舒张压 mmHg
static volatile float s_manual_bs = 0.0f;     // 血糖 mmol/L（0=未上报）

/* ------------------ WiFi 手动连接 / 扫描 运行时状态 ------------------ */
static volatile bool s_wifi_connect_requested = false; // 是否已请求手动连接（断线据此重连）
static volatile bool s_wifi_started = false;           // esp_wifi_start() 是否已调用（射频开关状态）
static volatile bool s_wifi_scan_running = false;      // 扫描任务是否进行中
static volatile bool s_wifi_scan_done = false;         // 扫描是否完成
#define IOT_WIFI_SCAN_MAX 20                            // 最多缓存 20 个 AP
static char s_scan_ssid[IOT_WIFI_SCAN_MAX][33];         // 扫描结果 SSID 缓存
static volatile int s_scan_count = 0;                   // 实际 AP 数量

/* ---------------- 槽位轮询（开机 / 手动开 WiFi 时） ----------------
 * 规则：
 *   1) 第一个“有配置”的槽位试 3 次；
 *   2) 还不成功就依次试后面的槽位，每个只试 1 次；
 *   3) 全部失败：置失败标志（界面弹「未连接 WiFi」）、关射频（下滑页开关回弹到关）。 */
#define WIFI_TRY_FIRST 2      /* 第一个有配置的槽位连 2 次（首连 + 1 次重试） */
#define WIFI_TRY_OTHER 1      /* 其余槽位的尝试次数 */

static volatile bool s_boot_scan = false;     /* 是否处在槽位轮询中 */
static volatile int  s_boot_first_slot = 0;   /* 第一个试的槽位（试 2 次的那个） */
static volatile int  s_boot_slot = 0;         /* 当前正在试的槽位 */
static volatile int  s_boot_try = 0;          /* 当前槽位已经试了几次 */
static volatile bool s_boot_failed = false;   /* 所有槽位都没连上（界面据此弹窗） */

/* 本次轮询的槽位顺序：order[0] 试 2 次，其余各试 1 次。
 * 默认 1→5；从开关页打开时会先试“当前槽位”，再按 1→5 补齐。 */
static int s_boot_order[IOT_WIFI_SLOT_MAX];
static int s_boot_order_n = 0;
static int s_boot_order_pos = 0;

/* ---------------- 手动连接状态机（配置页“连接”按钮用） ----------------
 * 为什么需要它：esp_wifi_connect() 在已连着 AP 时是空操作（IDF 文档要求先 disconnect），
 * 而界面只看 IOT_Wifi_IsConnected() 就永远显示“已连接”，随便填密码也成功。
 * 这里把“目标 SSID / 第几次 / 结果 / 原因”都记下来，界面轮询结果。 */
#define WIFI_MANUAL_TRY          1      /* 首连 1 次 + 重试 1 次 = 一共连 2 次，没上就报错 */
#define WIFI_MANUAL_TIMEOUT_MS   30000  /* 30 秒兜底：正常“两次失败”几秒就出结果，别抢在它前面判超时 */

static volatile int  s_conn_state = IOT_WIFI_CONN_IDLE;
static volatile int  s_conn_err   = IOT_WIFI_ERR_NONE;
static char          s_conn_target[33];   /* 本次要连的 SSID */
static char          s_conn_pass[65];     /* 本次要用的密码 */
static volatile int  s_conn_try   = 0;    /* 已经试了几次 */
static volatile TickType_t s_conn_t0 = 0; /* 开始时间，用于超时 */
static volatile bool s_conn_switch = false;       /* 正在主动断开旧 AP（这次断线不算失败） */
static volatile bool s_conn_pending_start = false;/* 射频刚打开，等 STA_START 再连 */
static volatile bool s_wifi_user_off = false;     /* 用户主动关的（断线后不要自动重连） */

/* 断线原因 → 给界面看的分类 */
static int wifi_reason_to_err(uint8_t reason)
{
    switch (reason) {
    case WIFI_REASON_AUTH_EXPIRE:                        /* 2 */
    case WIFI_REASON_MIC_FAILURE:                        /* 14 */
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:             /* 15：密码错最常见就是它 */
    case WIFI_REASON_AUTH_FAIL:                          /* 202 */
    case WIFI_REASON_HANDSHAKE_TIMEOUT:                  /* 204 */
        return IOT_WIFI_ERR_PASSWORD;
    case WIFI_REASON_NO_AP_FOUND:                        /* 201 */
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:  /* 210 */
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:  /* 211 */
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:      /* 212 */
        return IOT_WIFI_ERR_NO_AP;
    default:
        return IOT_WIFI_ERR_OTHER;
    }
}

/* 定长字符串拷贝：最多写 cap-1 字节，并且保证以 '\0' 结尾。
 *
 * 为什么不用 strncpy：GCC 从 -O2 起会做字符串截断分析，凡是
 * strncpy(dst, src, sizeof(dst) - 1) 这种"源可能正好占满"的写法都会报
 * -Wstringop-truncation；本工程编译选项带 -Werror=all，于是直接变成编译错误。
 * 之前用 -Og 时该分析不触发，所以这些写法一直没暴露。
 * 语义与原来一致（同样截到 cap-1），只是把结尾 NUL 变成显式保证。 */
static void copy_cstr(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || src == NULL || cap == 0)
        return;
    size_t n = 0;
    while (n + 1 < cap && src[n] != '\0')
        n++;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* 把 s_conn_target/s_conn_pass 写进 STA 配置；空密码按开放网络处理 */
static void wifi_apply_conn_config(void)
{
    wifi_config_t cfg = { 0 };
    cfg.sta.threshold.authmode = (s_conn_pass[0] != '\0') ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    copy_cstr((char *)cfg.sta.ssid, sizeof(cfg.sta.ssid), s_conn_target);
    copy_cstr((char *)cfg.sta.password, sizeof(cfg.sta.password), s_conn_pass);
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
}

/* 发起一次连接。射频刚 esp_wifi_start() 还没就绪时 connect 会返回 NOT_STARTED，
 * 这时挂起，等 STA_START 事件里再补——否则会白等到 20 秒超时。 */
static void wifi_conn_start(void)
{
    esp_err_t e = esp_wifi_connect();
    if (e == ESP_ERR_WIFI_NOT_STARTED) {
        s_conn_pending_start = true;
        ESP_LOGW(TAG, "射频还没就绪，等 STA_START 再连");
    } else if (e != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_connect 返回 %s", esp_err_to_name(e));
    }
}

/* 关射频（不动失败标志：自动失败后关射频用它） */
static void wifi_radio_off(void)
{
    s_wifi_connect_requested = false;
    s_wifi_user_off = true;          /* 这次断开是用户/流程主动的，断线回调别自动重连 */
    if (s_wifi_started) {
        esp_wifi_disconnect();
        esp_wifi_stop();
        s_wifi_started = false;
    }
    if (s_wifi_event_group != NULL) {
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        xEventGroupSetBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT);
    }
}

/* 不能在 WiFi 事件回调里直接 esp_wifi_stop()（它会等 WiFi 任务，容易卡死），
 * 所以起个一次性小任务，过 100ms 再关。
 *
 * 关的条件：确实没有连上、也没在连别的（100ms 里用户可能已经重新点了连接/扫描）。
 * 这样“没 WiFi”时射频一定停掉：首页图标不显示，下滑页开关自动回到关。 */
static volatile bool s_wifi_off_pending = false;

static void wifi_off_task(void *arg)
{
    (void)arg;
    s_wifi_off_pending = false;
    vTaskDelay(pdMS_TO_TICKS(100));
    if (!IOT_Wifi_IsConnected() &&
        s_conn_state != IOT_WIFI_CONN_CONNECTING &&
        !s_boot_scan)
        wifi_radio_off();
    vTaskDelete(NULL);
}

static void wifi_off_later(void)
{
    if (s_wifi_off_pending)          /* 已经在排队了，别叠好几个任务 */
        return;
    s_wifi_off_pending = true;
    if (xTaskCreate(wifi_off_task, "wifi_off", 2048, NULL, 3, NULL) != pdPASS)
        s_wifi_off_pending = false;
}

/* 连指定槽位；返回 false = 这个槽位没配置（调用方继续下一个） */
static bool wifi_try_slot(int slot, int first_slot)
{
    char ssid[33] = { 0 };
    char pass[65] = { 0 };
    if (!IOT_Wifi_LoadSlot(slot, ssid, sizeof(ssid), pass, sizeof(pass)) || ssid[0] == '\0')
        return false;

    wifi_config_t wc = { 0 };
    wc.sta.threshold.authmode = (pass[0] != '\0') ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    copy_cstr((char *)wc.sta.ssid, sizeof(wc.sta.ssid), ssid);
    copy_cstr((char *)wc.sta.password, sizeof(wc.sta.password), pass);

    s_boot_scan       = true;
    s_boot_first_slot = first_slot;
    s_boot_slot       = slot;
    s_boot_try        = 1;
    s_wifi_connect_requested = true;
    s_wifi_retry_count = 0;

    esp_wifi_set_config(WIFI_IF_STA, &wc);
    wifi_conn_start();          /* 射频刚起来时会挂到 STA_START 里补发 */
    ESP_LOGI(TAG, "连接 WiFi 槽位 %d：%s（%s）", slot, ssid,
             slot == first_slot ? "最多试 2 次" : "只试 1 次");
    return true;
}

/* 轮询阶段断线：当前槽位还有次数就重试，否则换下一个；全失败就收摊 */
static void wifi_boot_disconnected(void)
{
    int max_try = (s_boot_slot == s_boot_first_slot) ? WIFI_TRY_FIRST : WIFI_TRY_OTHER;

    if (s_boot_try < max_try) {
        s_boot_try++;
        esp_wifi_connect();
        ESP_LOGW(TAG, "槽位 %d 没连上，重试 %d/%d", s_boot_slot, s_boot_try, max_try);
        return;
    }

    /* 这个槽位次数用完：立刻换顺序表里的下一个 */
    while (++s_boot_order_pos < s_boot_order_n) {
        if (wifi_try_slot(s_boot_order[s_boot_order_pos], s_boot_first_slot))
            return;
    }

    ESP_LOGW(TAG, "所有已保存的 WiFi 都没连上");
    s_boot_scan  = false;
    s_boot_slot  = 0;
    s_boot_failed = true;
    s_wifi_connect_requested = false;
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    xEventGroupSetBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT);
    wifi_off_later();          /* 关射频：首页图标不显示、下滑页开关回到关 */
}

/** SNTP 校时完成回调：把刚校准的系统时间写进外部 RTC（掉电后靠它恢复时间） */
static void sntp_sync_cb(struct timeval *tv)
{
    (void)tv;
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    ESP_LOGI(TAG, "SNTP 校时完成: %04d-%02d-%02d %02d:%02d:%02d",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    if (RTC_IsAvailable() && RTC_SyncFromSystem())
        ESP_LOGI(TAG, "时间已写入外部 RTC");
}

#if !IOT_USE_EMQX_BROKER
/* 局域网 EMQX 是匿名的，不需要 token，这一段只在 OneNET 模式编译，
 * 免得 static 函数没用上被 -Werror=all 判成错误。 */

/* 把 base64 里的 + / = 转成 %2B %2F %3D（token 要求 URL 编码） */
static void url_escape_b64(const char *in, char *out, size_t out_size)
{
    size_t j = 0;
    for (size_t i = 0; in[i] != '\0' && j + 4 < out_size; i++) {
        char c = in[i];
        if (c == '+')      { memcpy(out + j, "%2B", 3); j += 3; }
        else if (c == '/') { memcpy(out + j, "%2F", 3); j += 3; }
        else if (c == '=') { memcpy(out + j, "%3D", 3); j += 3; }
        else               { out[j++] = c; }
    }
    out[j] = '\0';
}

/**
 * 生成 OneNET 设备级 token 作为 MQTT password：
 *   sign = base64( HMAC-SHA1( base64decode(设备密钥), "et\nsha1\nproducts/{产品ID}/devices/{设备名}\n2018-10-31" ) )
 *   token = version=2018-10-31&res=products%2F{pid}%2Fdevices%2F{dev}&et={+7天}&method=sha1&sign={url编码的sign}
 * 设备密钥就是控制台设备详情里的那串（也等于 API 的 sec_key）。
 */
static bool onenet_build_token(char *out, size_t out_size)
{
    unsigned char key[64];
    size_t key_len = 0;
    if (mbedtls_base64_decode(key, sizeof(key), &key_len,
                              (const unsigned char *)IOT_DEVICE_KEY, strlen(IOT_DEVICE_KEY)) != 0) {
        ESP_LOGE(TAG, "设备密钥 base64 解码失败");
        return false;
    }

    time_t now = time(NULL);
    long et = (long)now + 7 * 24 * 3600;   /* 有效期 7 天 */

    char sf[200];
    snprintf(sf, sizeof(sf), "%ld\nsha1\nproducts/%s/devices/%s\n2018-10-31",
             et, IOT_PRODUCT_ID, IOT_DEVICE_NAME);

    unsigned char mac[20];
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA1), 1);
    mbedtls_md_hmac_starts(&ctx, key, key_len);
    mbedtls_md_hmac_update(&ctx, (const unsigned char *)sf, strlen(sf));
    mbedtls_md_hmac_finish(&ctx, mac);
    mbedtls_md_free(&ctx);

    unsigned char sign_b64[48];
    size_t sign_len = 0;
    if (mbedtls_base64_encode(sign_b64, sizeof(sign_b64), &sign_len, mac, sizeof(mac)) != 0) {
        ESP_LOGE(TAG, "签名 base64 编码失败");
        return false;
    }
    sign_b64[sign_len < sizeof(sign_b64) ? sign_len : (sizeof(sign_b64) - 1)] = '\0';

    char sign_esc[80];
    url_escape_b64((const char *)sign_b64, sign_esc, sizeof(sign_esc));

    snprintf(out, out_size,
             "version=2018-10-31&res=products%%2F%s%%2Fdevices%%2F%s&et=%ld&method=sha1&sign=%s",
             IOT_PRODUCT_ID, IOT_DEVICE_NAME, et, sign_esc);
    return true;
}
#endif /* !IOT_USE_EMQX_BROKER */

/** WiFi/IP 事件：STA 连接、断线重试、获 IP 后 SNTP */
static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg; // 未使用参数，消除编译告警
    static bool s_sntp_started = false; // SNTP 只启动一次（重复 init 会断言失败）
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        /* 射频刚打开：如果这次是“手动连接”顺带开的射频，在这里发起连接 */
        if (s_conn_pending_start) {
            s_conn_pending_start = false;
            esp_wifi_connect();
        }
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *dis = (const wifi_event_sta_disconnected_t *)event_data;
        uint8_t reason = (dis != NULL) ? dis->reason : 0;

        /* 用户主动关 WiFi / 关射频：只清状态，绝不重连 */
        if (s_wifi_user_off || !s_wifi_started) {
            s_conn_switch = false;
            if (s_conn_state == IOT_WIFI_CONN_CONNECTING) {
                s_conn_state = IOT_WIFI_CONN_FAIL;
                s_conn_err   = IOT_WIFI_ERR_OTHER;
            }
            xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
            xEventGroupSetBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT);
            return;
        }

        /* 槽位轮询阶段：按「第一个 3 次、其余各 1 次」的规则换 SSID */
        if (s_boot_scan) {
            wifi_boot_disconnected();
            return;
        }

        /* 手动切换 AP：刚才是我们主动断的旧连接，现在去连新目标 */
        if (s_conn_switch) {
            s_conn_switch = false;
            s_wifi_retry_count = 0;
            esp_wifi_connect();
            return;
        }

        /* 手动连接目标 AP：按次数重试，用完记下原因给界面看 */
        if (s_conn_state == IOT_WIFI_CONN_CONNECTING) {
            if (s_conn_try < WIFI_MANUAL_TRY) {
                s_conn_try++;
                esp_wifi_connect();
                ESP_LOGW(TAG, "连 %s 没成功（reason=%u），重试 %d/%d",
                         s_conn_target, (unsigned)reason, s_conn_try, WIFI_MANUAL_TRY);
                return;
            }
            s_conn_err   = wifi_reason_to_err(reason);
            /* 手动连接（从扫描列表里挑的 AP）连两次都上不去，绝大多数就是密码/加密方式不对；
             * 其它零散原因也归到“密码错误”，别让用户看到含糊的“连接失败” */
            if (s_conn_err == IOT_WIFI_ERR_OTHER)
                s_conn_err = IOT_WIFI_ERR_PASSWORD;
            s_conn_state = IOT_WIFI_CONN_FAIL;
            s_wifi_connect_requested = false;
            ESP_LOGW(TAG, "连 %s 失败：reason=%u（%s）", s_conn_target, (unsigned)reason,
                     s_conn_err == IOT_WIFI_ERR_PASSWORD ? "密码错" :
                     s_conn_err == IOT_WIFI_ERR_NO_AP    ? "没找到这个 WiFi" : "其它原因");
            xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
            xEventGroupSetBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT);
            /* 没连上就关射频：首页图标消失，下滑页 WiFi 开关自动回弹到关 */
            wifi_off_later();
            return;
        }

        /* 之前连上过、后来掉了（路由器重启 / 走出范围）：自动重连几次。
         * 手动连接失败（FAIL）时不重连，免得拿着错密码死循环。 */
        if (s_conn_state != IOT_WIFI_CONN_FAIL && s_wifi_retry_count < WIFI_MAX_RETRY) {
            s_wifi_retry_count++;
            s_wifi_connect_requested = true;
            esp_wifi_connect();
            ESP_LOGI(TAG, "WiFi 掉线，重连 %d/%d", s_wifi_retry_count, WIFI_MAX_RETRY);
            return;
        }

        s_wifi_connect_requested = false; // 放弃本次连接请求
        if (s_conn_state != IOT_WIFI_CONN_FAIL)
            s_conn_state = IOT_WIFI_CONN_FAIL;   /* 重连次数用完 */
        /* 没连上网：清掉“已联网”标志（首页 WiFi 图标据此隐藏），
         * 同时置“等待结束”标志，别让上报任务永远卡在等待 WiFi 上 */
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        xEventGroupSetBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT);
        /* 重连次数用完还是没网：一样关射频，别让开关停在“开”但实际没 WiFi */
        wifi_off_later();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data; // 转换事件数据类型
        ESP_LOGI(TAG, "获取 IP: " IPSTR, IP2STR(&event->ip_info.ip)); // 打印拿到的 IP
        ESP_LOGI(TAG, "手机浏览器打开 http://" IPSTR "/ 就能换壁纸、改字体颜色",
                 IP2STR(&event->ip_info.ip));
        s_wifi_retry_count = 0; // 成功后清零重连次数
        s_wifi_connect_requested = false; // 连接已完成
        s_boot_scan   = false;   // 轮询结束
        s_boot_slot   = 0;
        s_boot_failed = false;

        /* 手动连接的结果：确认连上的就是刚才选的那个 AP（不是旧 AP 残留的 IP）。
         * 用 != IDLE 判断：超时后才连上也认，别让界面一直停在“连接超时”。 */
        if (s_conn_state != IOT_WIFI_CONN_IDLE) {
            wifi_ap_record_t ap;
            if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK &&
                strncmp((const char *)ap.ssid, s_conn_target, 32) != 0) {
                s_conn_state = IOT_WIFI_CONN_FAIL;
                s_conn_err   = IOT_WIFI_ERR_OTHER;
                ESP_LOGW(TAG, "IP 到手但连上的不是 %s（当前 %s），按失败处理",
                         s_conn_target, (const char *)ap.ssid);
            } else {
                s_conn_state = IOT_WIFI_CONN_OK;
                s_conn_err   = IOT_WIFI_ERR_NONE;
            }
        } else {
            /* 开机 / 槽位轮询连上的：也标记成“有连接”，掉线后才走自动重连 */
            s_conn_state = IOT_WIFI_CONN_OK;
            s_conn_err   = IOT_WIFI_ERR_NONE;
        }
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT); // 已联网：首页 WiFi 图标显示
        xEventGroupSetBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT); // 等待流程结束，上报任务可以往下走了

        /* WiFi 刚恢复（掉线重连/重启路由器）：主动叫醒 MQTT，别等它 10s 一次的自动重连，
         * 否则云端会白掉线二十多秒。首次开机时 s_mqtt_client 还是 NULL，跳过。 */
        if (!s_mqtt_connected && s_mqtt_client != NULL) {
            (void)esp_mqtt_client_reconnect(s_mqtt_client);
        }
        /*
         * 对时：这里主要用于后续需要时间戳的场景（例如日志/历史记录/上云字段扩展）。
         * MQTT 鉴权用的时间戳取系统时间（UTC），SNTP 未完成时用 1970 也不影响（平台不校验）。
         */
        setenv("TZ", "CST-8", 1); // 设置东八区
        tzset(); // 应用时区
        if (!s_sntp_started) {
            esp_sntp_setoperatingmode(SNTP_OPMODE_POLL); // SNTP 轮询模式
            esp_sntp_setservername(0, "ntp.aliyun.com"); // 配置 NTP 服务器
            esp_sntp_set_time_sync_notification_cb(sntp_sync_cb); // 同步完成后写 RTC
            esp_sntp_init(); // 启动 SNTP
            s_sntp_started = true;
        }
    }
}

/** 初始化 STA netif、注册事件、设为 STA 模式；默认不开射频 */
static void wifi_init_sta(void)
{
    s_wifi_event_group = xEventGroupCreate(); // 创建 WiFi 事件组
    esp_netif_create_default_wifi_sta(); // 创建默认 STA 网卡

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT(); // 默认 WiFi 初始化参数
    esp_wifi_init(&cfg); // 初始化 WiFi 驱动

    esp_event_handler_instance_t instance_any_id, instance_got_ip; // 事件处理句柄
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &instance_any_id); // 注册 WiFi 事件
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, &instance_got_ip); // 注册 IP 事件

    /* 开机默认打开网络：启动射频，按槽位轮询连接
     * （第一个有配置的槽位试 3 次，仍不行再依次试后面每个 1 次） */
    esp_wifi_set_mode(WIFI_MODE_STA); // 设置为 STA 模式
    esp_wifi_start();
    s_wifi_started = true;

    IOT_Wifi_AutoConnect();
}

/* ---------------- 云端下发阈值（OneNET 设置设备属性） ---------------- */
/* 物模型里需要有这几个可写(rw)属性，名字必须和这里一致：
 * hr_high hr_low spo2_low sbp_high sbp_low dbp_high dbp_low temp_high temp_low bs_high bs_low */
#define APPLY_INT(key, field) do { \
        cJSON *it_ = prop_value(props, key); \
        if (cJSON_IsNumber(it_)) { \
            int v_ = (int)(it_->valuedouble); \
            if (g_thresholds.field != v_) { g_thresholds.field = v_; changed = true; } \
        } \
    } while (0)
#define APPLY_FLOAT(key, field) do { \
        cJSON *it_ = prop_value(props, key); \
        if (cJSON_IsNumber(it_)) { \
            float v_ = (float)(it_->valuedouble); \
            if (g_thresholds.field != v_) { g_thresholds.field = v_; changed = true; } \
        } \
    } while (0)

/** OneNET 的属性是 {"value":xxx} 形式；兼容直接给数字的写法 */
static cJSON *prop_value(cJSON *props, const char *key)
{
    cJSON *it = cJSON_GetObjectItem(props, key);
    if (cJSON_IsObject(it)) {
        cJSON *v = cJSON_GetObjectItem(it, "value");
        if (v != NULL)
            return v;
    }
    return it;
}

/**
 * 解析属性设置的 payload 并写入 g_thresholds，返回是否有改动。
 * payload 形如 {"id":"123","params":{"hr_high":{"value":130},...}}
 * 只处理页面上改过的字段，未下发的字段保持不变；Alert_Save 内部会限幅并修正上下限关系。
 */
static bool apply_threshold_json(const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (root == NULL) {
        ESP_LOGW(TAG, "属性设置 JSON 解析失败");
        return false;
    }

    bool changed = false;
    cJSON *props = cJSON_GetObjectItem(root, "params");
    if (!cJSON_IsObject(props))
        props = cJSON_GetObjectItem(root, "properties");   /* 兼容旧格式 */

    if (cJSON_IsObject(props)) {
        APPLY_INT("hr_high", hr_high);
        APPLY_INT("hr_low", hr_low);
        APPLY_INT("spo2_low", spo2_low);
        APPLY_INT("sbp_high", sbp_high);
        APPLY_INT("sbp_low", sbp_low);
        APPLY_INT("dbp_high", dbp_high);
        APPLY_INT("dbp_low", dbp_low);
        APPLY_FLOAT("temp_high", temp_high);
        APPLY_FLOAT("temp_low", temp_low);
        APPLY_FLOAT("bs_high", bs_high);
        APPLY_FLOAT("bs_low", bs_low);

        /* 显示设置：自动息屏时长（秒）。走同一条属性设置通道，但它不是报警阈值，
         * 所以单独取出来交给 UI 层（内部会限幅到 5~120 并写 NVS）。 */
        cJSON *bs = prop_value(props, "blank_sec");
        if (cJSON_IsNumber(bs)) {
            int sec = (int)(bs->valuedouble);
            if (sec != lv_ui_get_auto_blank_sec()) {
                lv_ui_set_auto_blank_sec(sec);
                changed = true;
            }
        }

        /* 触摸亮屏开关：accept true/false 与 1/0 两种写法 */
        cJSON *tw = prop_value(props, "touch_wake");
        if (cJSON_IsBool(tw) || cJSON_IsNumber(tw)) {
            bool on = cJSON_IsBool(tw) ? cJSON_IsTrue(tw) : (tw->valuedouble != 0);
            if (on != lv_ui_get_touch_wake()) {
                lv_ui_set_touch_wake(on);
                changed = true;
            }
        }

        /* 心率显示平滑强度 70~95（对应 alpha 0.70~0.95） */
        cJSON *hs = prop_value(props, "hr_smooth");
        if (cJSON_IsNumber(hs)) {
            int v = (int)(hs->valuedouble);
            if (v != Health_GetHrSmooth()) {
                Health_SetHrSmooth(v);
                changed = true;
            }
        }

        /* 佩戴灵敏度：绿光 DC 门槛 1000~4000 */
        cJSON *cd = prop_value(props, "contact_dc");
        if (cJSON_IsNumber(cd)) {
            int v = (int)(cd->valuedouble);
            if (v != Health_GetContactDc()) {
                Health_SetContactDc(v);
                changed = true;
            }
        }

        /* 心率上限 100~180 BPM */
        cJSON *hm = prop_value(props, "hr_max");
        if (cJSON_IsNumber(hm)) {
            int v = (int)(hm->valuedouble);
            if (v != Health_GetHrMax()) {
                Health_SetHrMax(v);
                changed = true;
            }
        }

        /* 心率测量下限 30~100 BPM */
        cJSON *hn = prop_value(props, "hr_min");
        if (cJSON_IsNumber(hn)) {
            int v = (int)(hn->valuedouble);
            if (v != Health_GetHrMin()) {
                Health_SetHrMin(v);
                changed = true;
            }
        }

        /* 灯光强度（LED 驱动电流）5~20mA：30102 管红光+红外，30101 管绿光 */
        cJSON *gd = prop_value(props, "green_drive");
        if (cJSON_IsNumber(gd)) {
            int v = (int)(gd->valuedouble);
            if (v != MAX30102_GetGreenDriveMa()) {
                MAX30102_SetGreenDriveMa(v);
                changed = true;
            }
        }
    }
    cJSON_Delete(root);

    if (changed) {
        Alert_Save();   /* 写 NVS，并把越界值/颠倒的上下限修正 */
        ESP_LOGI(TAG, "云端阈值已更新: hr %d~%d spo2>=%d temp %.1f~%.1f bp %d/%d~%d/%d",
                 g_thresholds.hr_low, g_thresholds.hr_high, g_thresholds.spo2_low,
                 (double)g_thresholds.temp_low, (double)g_thresholds.temp_high,
                 g_thresholds.sbp_low, g_thresholds.dbp_low,
                 g_thresholds.sbp_high, g_thresholds.dbp_high);
    }
    return changed;
}

/** 回复属性设置请求（在 MQTT 上报任务里发，避免在事件回调里调 MQTT API） */
static void publish_prop_set_response(void)
{
    if (!s_prop_resp_pending || s_mqtt_client == NULL)
        return;
    char ack[96];
    snprintf(ack, sizeof(ack), "{\"id\":\"%s\",\"code\":200,\"msg\":\"success\"}", s_prop_resp_id);
    esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_SET_REPLY, ack, 0, 1, 0);
    s_prop_resp_pending = false;
}

/** 从属性设置 payload 里取出字符串属性（兼容 {"value":...} 和裸字符串两种写法） */
static const char *prop_string(cJSON *props, const char *key)
{
    cJSON *it = cJSON_GetObjectItem(props, key);
    if (it == NULL)
        return NULL;
    if (cJSON_IsObject(it)) {
        cJSON *v = cJSON_GetObjectItem(it, "value");
        if (cJSON_IsString(v) && v->valuestring != NULL)
            return v->valuestring;
        return NULL;
    }
    if (cJSON_IsString(it) && it->valuestring != NULL)
        return it->valuestring;
    return NULL;
}

/** 从属性设置 payload 里取出 message（文字）和 message_img（base64 JPEG），交给 LVGL 弹窗 */
static void apply_message_json(cJSON *root)
{
    cJSON *props = cJSON_GetObjectItem(root, "params");
    if (!cJSON_IsObject(props))
        props = cJSON_GetObjectItem(root, "properties");   /* 兼容旧格式 */
    if (!cJSON_IsObject(props))
        return;

    const char *text = prop_string(props, "message");
    const char *img  = prop_string(props, "message_img");

    if ((text == NULL || text[0] == '\0') && (img == NULL || img[0] == '\0'))
        return;

    /* 图片解码失败（属性没配够长度 / 不是 160×90 / base64 坏了）就只显示文字，别整个弹窗都不弹 */
    bool img_ok = false;
    if (img != NULL && img[0] != '\0')
        img_ok = MsgImage_LoadBase64Jpeg(img, strlen(img));

    if (img_ok)
        lv_ui_show_message_image(text != NULL ? text : "");
    else
        lv_ui_show_message(text != NULL ? text : "");

    ESP_LOGI(TAG, "收到网页消息：文字 %d 字节%s", text != NULL ? (int)strlen(text) : 0,
             img_ok ? " + 1 张图" : (img != NULL ? "（图片解码失败，只显示文字）" : ""));
}

/** 解析属性设置里的 ota_cmd（"check" / "upgrade"），触发 OTA 动作 */
static void apply_ota_cmd_json(cJSON *root)
{
    cJSON *props = cJSON_GetObjectItem(root, "params");
    if (!cJSON_IsObject(props))
        props = cJSON_GetObjectItem(root, "properties");   /* 兼容旧格式 */
    if (!cJSON_IsObject(props))
        return;

    cJSON *it = cJSON_GetObjectItem(props, "ota_cmd");
    const char *cmd = NULL;
    if (cJSON_IsObject(it)) {
        cJSON *v = cJSON_GetObjectItem(it, "value");
        if (cJSON_IsString(v) && v->valuestring != NULL)
            cmd = v->valuestring;
    } else if (cJSON_IsString(it) && it->valuestring != NULL) {
        cmd = it->valuestring;
    }
    /* 壁纸直链：ota_url 属性（公网可访问的 wp.bin 地址，http 或 https 都行）
     * 和 ota_cmd 分开是因为 URL 动辄 60~120 字符，塞不进 32 字符的指令属性 */
    cJSON *uit = cJSON_GetObjectItem(props, "ota_url");
    const char *wp_url = NULL;
    if (cJSON_IsObject(uit)) {
        cJSON *uv = cJSON_GetObjectItem(uit, "value");
        if (cJSON_IsString(uv) && uv->valuestring != NULL)
            wp_url = uv->valuestring;
    } else if (cJSON_IsString(uit) && uit->valuestring != NULL) {
        wp_url = uit->valuestring;
    }
    if (wp_url != NULL &&
        (strncmp(wp_url, "http://", 7) == 0 || strncmp(wp_url, "https://", 8) == 0)) {
        ESP_LOGI(TAG, "网页下发：壁纸直链 %s", wp_url);
        if (!Wallpaper_StartDownload(wp_url))
            ESP_LOGW(TAG, "壁纸下载启动失败");
    }

    if (cmd == NULL || cmd[0] == '\0')
        return;

    if (strcmp(cmd, "check") == 0) {
        ESP_LOGI(TAG, "网页下发：检查更新");
        OTA_CheckAsync();
    } else if (strcmp(cmd, "upgrade") == 0) {
        ESP_LOGI(TAG, "网页下发：立即升级");
        if (!OTA_StartUpgradeAsync())
            ESP_LOGW(TAG, "当前没有可升级任务（先点检查更新）");
    } else if (strncmp(cmd, "wp:", 3) == 0) {
        /* 网页“换壁纸”走这条：ota_cmd = "wp:192.168.1.23"，图由本机小服务托管 */
        char u[192];
        snprintf(u, sizeof(u), "http://%s:8899/wp.bin", cmd + 3);
        ESP_LOGI(TAG, "网页下发：更换首页壁纸 %s", u);
        if (!Wallpaper_StartDownload(u))
            ESP_LOGW(TAG, "壁纸下载启动失败");
    } else if (strncmp(cmd, "color:", 6) == 0) {
        uint32_t rgb = (uint32_t)strtoul(cmd + 6, NULL, 16);
        ESP_LOGI(TAG, "网页下发：首页字色 #%06lX", (unsigned long)rgb);
        Wallpaper_SetTextColor(rgb);
    } else {
        ESP_LOGW(TAG, "未知 ota_cmd: %s", cmd);
    }
}

/** 维护 s_mqtt_connected 标志；连接成功后订阅属性设置 Topic */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    (void)handler_args; // 未使用参数
    (void)base; // 未使用参数
    esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED: {
                s_mqtt_connected = true; // 置连接成功标志
                if (s_report_task_h != NULL) {
                    xTaskNotifyGive(s_report_task_h);   /* 立刻唤醒上报任务去补传缓存 */
                }
                esp_mqtt_client_subscribe(ev->client, IOT_TOPIC_SET, 1);
                esp_mqtt_client_subscribe(ev->client, IOT_TOPIC_OTA_INFORM, 1);
                esp_mqtt_client_subscribe(ev->client, IOT_TOPIC_POST_REPLY, 1);
                ESP_LOGI(TAG, "MQTT 已连接，已订阅 %s / ota/inform / post/reply", IOT_TOPIC_SET);

#if IOT_USE_EMQX_BROKER
                /* 联调：上线立刻发一条 retained 在线状态（遗嘱里发的是 offline），
                 * 后端靠 yihu/status/{dev} 判在线/离线，不用再加心跳。 */
                {
                    char ipstr[16] = "-";
                    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
                    esp_netif_ip_info_t ipi;
                    if (sta != NULL && esp_netif_get_ip_info(sta, &ipi) == ESP_OK && ipi.ip.addr != 0)
                        snprintf(ipstr, sizeof(ipstr), IPSTR, IP2STR(&ipi.ip));

                    char online[96];
                    snprintf(online, sizeof(online),
                             "{\"online\":true,\"fw\":\"%s\",\"ip\":\"%s\"}",
                             OTA_CurrentVersion(), ipstr);
                    esp_mqtt_client_publish(ev->client, IOT_TOPIC_LOCAL_STATUS, online, 0, 1, 1);
                    ESP_LOGI(TAG, "上线状态已发布 %s -> %s", online, IOT_TOPIC_LOCAL_STATUS);
                }
#endif
            }
            break;
        case MQTT_EVENT_DISCONNECTED:
            s_mqtt_connected = false; // 清连接标志
            ESP_LOGI(TAG, "MQTT 已断开"); // 打印断开日志
            break;
        case MQTT_EVENT_ERROR:
            s_mqtt_connected = false; // 出错时也清标志
            ESP_LOGE(TAG, "MQTT 事件错误"); // 打印错误
            break;
        case MQTT_EVENT_DATA: {
                if (ev->topic == NULL)
                    break;

                /* ---- 属性上报回执：平台校验失败时这里能看到原始错误码 ---- */
                if (strstr(ev->topic, "/thing/property/post/reply") != NULL) {
                    char rbuf[256];
                    int n = ev->data_len;
                    if (n > 0 && n < (int)sizeof(rbuf)) {
                        memcpy(rbuf, ev->data, n);
                        rbuf[n] = '\0';
                        ESP_LOGW(TAG, "上报回执: %s", rbuf);
                    }
                    break;
                }

                /* ---- 平台 OTA 升级通知：先回 ACK（20 秒内），再触发检查 ----
                 * 只订阅不回复，平台会一直等，控制台上“验证升级”就会一直转圈。 */
                if (strstr(ev->topic, "/ota/inform") != NULL) {
                    char obuf[256];
                    if (ev->data_len <= 0 || ev->data_len >= (int)sizeof(obuf))
                        break;
                    memcpy(obuf, ev->data, ev->data_len);
                    obuf[ev->data_len] = '\0';

                    char msg_id[14] = "";
                    cJSON *oroot = cJSON_Parse(obuf);
                    if (oroot != NULL) {
                        cJSON *oid = cJSON_GetObjectItem(oroot, "id");
                        if (cJSON_IsString(oid) && oid->valuestring != NULL)
                            snprintf(msg_id, sizeof(msg_id), "%s", oid->valuestring);
                        cJSON_Delete(oroot);
                    }

                    char ack[128];
                    snprintf(ack, sizeof(ack),
                             "{\"id\":\"%s\",\"code\":200,\"msg\":\"success\"}", msg_id);
                    esp_mqtt_client_publish(ev->client, IOT_TOPIC_OTA_INFORM_REPLY, ack, 0, 1, 0);
                    ESP_LOGI(TAG, "收到 OTA 通知，已回 ACK: %s", ack);

                    OTA_CheckAsync();   /* 走 fuse-ota 接口去查任务 */
                    break;
                }

                if (strstr(ev->topic, "/thing/property/set") == NULL)
                    break;
                /* 分片消息不处理（阈值 payload 很小，正常都是一帧收完） */
                if (ev->data_len != ev->total_data_len) {
                    ESP_LOGW(TAG, "属性设置分片消息忽略 len=%d/%d", ev->data_len, ev->total_data_len);
                    break;
                }
                /* 静态缓冲，避免 MQTT 任务栈上放 4KB（网页文字最多 2000 字） */
                static char buf[4096];
                if (ev->data_len <= 0 || ev->data_len >= (int)sizeof(buf))
                    break;
                memcpy(buf, ev->data, ev->data_len);
                buf[ev->data_len] = '\0';

                /* 取出消息 id，回 set_reply 时必须原样带回；同时处理 message 文本 */
                cJSON *root = cJSON_Parse(buf);
                cJSON *id = (root != NULL) ? cJSON_GetObjectItem(root, "id") : NULL;
                if (cJSON_IsString(id)) {
                    snprintf(s_prop_resp_id, sizeof(s_prop_resp_id), "%s", id->valuestring);
                } else {
                    s_prop_resp_id[0] = '\0';
                }
                if (root != NULL) {
                    apply_message_json(root);
                    apply_ota_cmd_json(root);   /* 网页「固件升级」按钮下发的指令 */
                    cJSON_Delete(root);
                }

                s_prop_resp_pending = true;
                apply_threshold_json(buf);

                if (s_report_task_h != NULL)
                    xTaskNotifyGive(s_report_task_h); // 立即唤醒上报任务：回复 + 回传新阈值
            }
            break;
        default:
            break; // 其他事件忽略
    }
}

/** 组装 OTA 状态串 "1.0.3|downloading|45|172.20.10.5"，给网页「固件升级」面板用
 *  第 4 段是手表当前局域网 IP：网页读它就能自动发现手表，不用手填地址 */
static void iot_ota_state_str(char *buf, size_t n)
{
    const char *st = "idle";
    int pct = 0;

    ota_upgrade_state_t us = OTA_UpgradeState();
    ota_check_state_t   cs = OTA_CheckState();

    if (us == OTA_UPGRADE_RUNNING)        { st = "downloading"; pct = OTA_UpgradeProgress(); }
    else if (us == OTA_UPGRADE_DONE)      { st = "done"; pct = 100; }
    else if (us == OTA_UPGRADE_FAILED)    { st = "failed"; }
    else if (cs == OTA_CHECK_RUNNING)     { st = "checking"; }
    else if (cs == OTA_CHECK_AVAILABLE)   { st = "found"; }
    else if (cs == OTA_CHECK_UP_TO_DATE)  { st = "latest"; }
    else if (cs == OTA_CHECK_FAILED)      { st = "error"; }

    char ipstr[16] = "-";
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ipi;
    if (sta != NULL && esp_netif_get_ip_info(sta, &ipi) == ESP_OK && ipi.ip.addr != 0)
        snprintf(ipstr, sizeof(ipstr), IPSTR, IP2STR(&ipi.ip));

    snprintf(buf, n, "%s|%s|%d|%s", OTA_CurrentVersion(), st, pct, ipstr);
}

/** 单独上报 ota_state（版本|状态|进度|IP）。失败只影响这一条，不会连累体征数据 */
static void mqtt_publish_ota_state(void)
{
    if (!s_mqtt_client || !s_mqtt_connected)
        return;

    static unsigned int s_ota_id = 9000;
    char st[48];
    char buf[192];
    iot_ota_state_str(st, sizeof(st));
    snprintf(buf, sizeof(buf),
             "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{\"ota_state\":{\"value\":\"%s\"}}}",
             ++s_ota_id, st);
    esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_POST, buf, 0, 1, 0);
}

/** 单独上报 deep_sleep_minutes（今日累计深睡分钟）。值没变就不发。
 *
 *  为什么独立成一条而不是塞进主报文：OneNET 物模型里没登记的新属性会让**整条**报文被丢弃
 *  （历史上 ota_state 这么干过，体温和电量跟着一起停更）。隔离之后最坏情况只是这个字段不显示，
 *  心率/体温照常上报。
 *
 *  注意：**仍需在 OneNET 控制台的物模型里加一个属性** identifier = deep_sleep_minutes、
 *  数据类型 int32、单位 分钟，否则这条会被平台丢掉（但不会影响其它数据）。
 */
static void mqtt_publish_deep_sleep(int deep_min)
{
    if (!s_mqtt_client || !s_mqtt_connected)
        return;

    static int s_last_deep_min = -1;
    if (deep_min == s_last_deep_min)
        return;

    static unsigned int s_deep_id = 9100;
    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{\"deep_sleep_minutes\":{\"value\":%d}}}",
             ++s_deep_id, deep_min);
    if (esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_POST, buf, 0, 1, 0) >= 0)
        s_last_deep_min = deep_min;   /* 发成功才记录，失败下一轮重试 */
}

/* ------------------------------------------------------------------
 *  颐护智联联调：事件上报（模式 B）
 * ------------------------------------------------------------------ */

/** 发布一条事件到 yihu/watch/{dev}/event。
 *  type     : fall_suspected / sos / hr_abnormal / spo2_low / sensor_fault
 *  stage    : local_confirm / canceled / escalated
 *  severity : critical / warning / info
 *  evidence : 直接拼进 JSON 的片段（自带花括号），没有就传 NULL
 *  非联调模式（IOT_USE_EMQX_BROKER=0）下是空函数，调用点不用改。
 */
void IOT_PublishEvent(const char *type, const char *stage, const char *severity, const char *evidence)
{
#if IOT_USE_EMQX_BROKER
    if (type == NULL || s_mqtt_client == NULL || !s_mqtt_connected) {
        ESP_LOGW(TAG, "事件 %s 未发送（MQTT 未连接）", (type != NULL) ? type : "?");
        return;
    }

    static unsigned int s_evt_seq = 0;   /* 本机自增序号，保证 event_id 不重复 */
    char evt_id[48];
    snprintf(evt_id, sizeof(evt_id), "EVT-%s-%u", IOT_DEVICE_NAME, ++s_evt_seq);

    long long ts_ms = (long long)time(NULL) * 1000LL;
    if (ts_ms < 1600000000000LL)
        ts_ms = 0;   /* SNTP 还没对上：ts 交 0，让后端按服务器时间入库 */

    char buf[384];
    if (evidence != NULL && evidence[0] != '\0') {
        snprintf(buf, sizeof(buf),
                 "{\"event_id\":\"%s\",\"type\":\"%s\",\"stage\":\"%s\",\"severity\":\"%s\",\"ts\":%lld,\"evidence\":%s}",
                 evt_id, type,
                 (stage != NULL) ? stage : "escalated",
                 (severity != NULL) ? severity : "critical",
                 ts_ms, evidence);
    } else {
        snprintf(buf, sizeof(buf),
                 "{\"event_id\":\"%s\",\"type\":\"%s\",\"stage\":\"%s\",\"severity\":\"%s\",\"ts\":%lld}",
                 evt_id, type,
                 (stage != NULL) ? stage : "escalated",
                 (severity != NULL) ? severity : "critical",
                 ts_ms);
    }

    int mid = esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_LOCAL_EVENT, buf, 0, 1, 0);
    ESP_LOGW(TAG, "事件已上报 type=%s msg_id=%d topic=%s", type, mid, IOT_TOPIC_LOCAL_EVENT);
#else
    (void)type; (void)stage; (void)severity; (void)evidence;
#endif
}

/** 疑似跌倒事件：把三段式判据的实测值一起带上，后端好判断严重程度 */
void IOT_PublishFallEvent(float freefall_g, float impact_g, uint32_t still_ms)
{
    char ev[192];
    snprintf(ev, sizeof(ev),
             "{\"freefall_g\":%.2f,\"impact_g\":%.2f,\"still_sec\":%.1f,"
             "\"summary\":\"自由落体→落地冲击→静止\"}",
             (double)freefall_g, (double)impact_g, (double)still_ms / 1000.0);
    IOT_PublishEvent("fall_suspected", "escalated", "critical", ev);
}

/** 单独上报 blank_sec（自动息屏秒数）。
 *  网页改完时长后要靠这条回传确认，否则页面只能一直显示"下发中"。
 *  同样独立成一条：物模型没登记这个属性时被丢的只是它自己，不连累主报文。 */
static void mqtt_publish_blank_sec(int sec)
{
    if (!s_mqtt_client || !s_mqtt_connected)
        return;

    static int s_last_sec = -1;
    if (sec == s_last_sec)
        return;

    static unsigned int s_id = 9200;
    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{\"blank_sec\":{\"value\":%d}}}",
             ++s_id, sec);
    if (esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_POST, buf, 0, 1, 0) >= 0)
        s_last_sec = sec;
}

/** 单独上报 sleep_thr_hours（睡眠充足阈值，小时）。
 *  手表设置页里改，网页据此判断"睡眠不足"，两边用同一个数字，不再是各写各的。
 *  同样是独立报文：属性没登记时只丢这一条。 */
static void mqtt_publish_sleep_thr(float hours)
{
    if (!s_mqtt_client || !s_mqtt_connected)
        return;

    static float s_last_h = -1.0f;
    if (hours == s_last_h)
        return;

    static unsigned int s_id = 9300;
    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{\"sleep_thr_hours\":{\"value\":%.1f}}}",
             ++s_id, (double)hours);
    if (esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_POST, buf, 0, 1, 0) >= 0)
        s_last_h = hours;
}

/** 单独上报 touch_wake（触摸亮屏开关）。网页改完要靠它回传确认。 */
static void mqtt_publish_touch_wake(bool on)
{
    if (!s_mqtt_client || !s_mqtt_connected)
        return;

    static int s_last = -1;
    if ((int)on == s_last)
        return;

    static unsigned int s_id = 9400;
    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{\"touch_wake\":{\"value\":%d}}}",
             ++s_id, on ? 1 : 0);
    if (esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_POST, buf, 0, 1, 0) >= 0)
        s_last = (int)on;
}

/** 单独上报 hr_smooth（心率显示平滑强度）。网页改完要靠它回传确认。 */
static void mqtt_publish_hr_smooth(int v)
{
    if (!s_mqtt_client || !s_mqtt_connected)
        return;

    static int s_last = -1;
    if (v == s_last)
        return;

    static unsigned int s_id = 9500;
    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{\"hr_smooth\":{\"value\":%d}}}",
             ++s_id, v);
    if (esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_POST, buf, 0, 1, 0) >= 0)
        s_last = v;
}

/** 通用：单独上报一个 int 属性（心率校准参数用）。identifier 固定由调用者传。 */
static void mqtt_publish_int_prop(const char *identifier, int v)
{
    if (!s_mqtt_client || !s_mqtt_connected)
        return;

    static int  s_last[4];
    static char s_keys[4][16];   /* 存字符串内容，不存指针 */
    static bool s_used[4];
    static unsigned int s_id = 9600;

    /* 按 identifier **内容**找槽位。
     * 原实现用 s_keys[i] == identifier 指针比较——字符串字面量是否被编译器合并
     * 不由标准保证，不合并时槽位会错乱、导致参数只在第一次上报。 */
    int slot = -1;
    for (int i = 0; i < 4; i++) {
        if (s_used[i] && strcmp(s_keys[i], identifier) == 0) { slot = i; break; }
        if (!s_used[i] && slot < 0) slot = i;
    }
    if (slot < 0) return;
    if (s_used[slot] && s_last[slot] == v) return;

    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{\"%s\":{\"value\":%d}}}",
             ++s_id, identifier, v);
    if (esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_POST, buf, 0, 1, 0) >= 0) {
        snprintf(s_keys[slot], sizeof(s_keys[slot]), "%s", identifier);
        s_used[slot] = true;
        s_last[slot] = v;
    }
}

/*
 * 上报一帧属性到 OneNET（OneJson 物模型）
 *
 * Payload：{"id":"<递增>","version":"1.0","params":{"heart_rate":{"value":80},...}}
 *
 * 字段说明：
 * - body_temp / body_humidity 未测量时填 0，平台侧按 >0 判断是否有效
 * - blood_glucose 按 mg/dL 整数上报（网页按 mmol/L 显示）
 * - sleep_minutes 只在数值变化时上报（睡眠页更新后），云端保留上次值，网页一直显示
 */
/* ---------------- 断网期间的体征缓存 ----------------
 * 测量时射频是关的，这期间的采集值先放 RAM，联网后按原始时间戳逐条补传。
 * 64 条约 2.6KB：5s 一帧能存 5 分钟，30s 一帧能存半小时。 */
#define IOT_QUEUE_SIZE 64

typedef struct {
    IOT_Report_Data_t data;
    int64_t ts_ms;          /* 采集时刻（epoch ms）；0 表示当时还没校时 */
} IOT_QueuedReport;

static IOT_QueuedReport s_q[IOT_QUEUE_SIZE];
static int s_q_head = 0;
static int s_q_tail = 0;
static int s_q_count = 0;
static SemaphoreHandle_t s_q_lock = NULL;

/* 当前真实时间（ms）。SNTP 没同步时返回 0，让平台按服务器时间入库 */
static int64_t iot_now_ms(void)
{
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0) {
        return 0;
    }
    if (tv.tv_sec < 1700000000) {     /* 2023 年之前 = 还没校时 */
        return 0;
    }
    return (int64_t)tv.tv_sec * 1000 + (int64_t)(tv.tv_usec / 1000);
}

static void iot_queue_push(const IOT_Report_Data_t *d, int64_t ts)
{
    if (s_q_lock == NULL) {
        return;
    }
    xSemaphoreTake(s_q_lock, portMAX_DELAY);
    if (s_q_count >= IOT_QUEUE_SIZE) {          /* 满了丢最旧的一条 */
        s_q_head = (s_q_head + 1) % IOT_QUEUE_SIZE;
        s_q_count--;
    }
    s_q[s_q_tail].data = *d;
    s_q[s_q_tail].ts_ms = ts;
    s_q_tail = (s_q_tail + 1) % IOT_QUEUE_SIZE;
    s_q_count++;
    xSemaphoreGive(s_q_lock);
}

static bool iot_queue_pop(IOT_QueuedReport *out)
{
    if (s_q_lock == NULL) {
        return false;
    }
    bool ok = false;
    xSemaphoreTake(s_q_lock, portMAX_DELAY);
    if (s_q_count > 0) {
        *out = s_q[s_q_head];
        s_q_head = (s_q_head + 1) % IOT_QUEUE_SIZE;
        s_q_count--;
        ok = true;
    }
    xSemaphoreGive(s_q_lock);
    return ok;
}

static int iot_queue_count(void)
{
    if (s_q_lock == NULL) {
        return 0;
    }
    xSemaphoreTake(s_q_lock, portMAX_DELAY);
    int n = s_q_count;
    xSemaphoreGive(s_q_lock);
    return n;
}

static bool mqtt_publish_property(const IOT_Report_Data_t *data, int64_t ts_ms)
{
    if (!s_mqtt_client || !s_mqtt_connected) return false; // 未连接则不发布

    static unsigned int s_msg_id = 0;   /* OneNET 要求每条上报带唯一 id */
    if (++s_msg_id == 0) s_msg_id = 1;

    /* 睡眠时长变化才带这条属性，省流量；平台会保留上一次的值 */
    static int s_last_sleep_min = -1;
    bool with_sleep = (data->sleep_minutes != s_last_sleep_min);


    /* 补传（ts_ms>0）时每个属性带自己的采集时间，云端历史里就落在当时那个点；
     * 实时上报（ts_ms=0）不带 time，用服务器时间，报文也更短。 */
    char tbuf[40] = "";
    if (ts_ms > 0) {
        snprintf(tbuf, sizeof(tbuf), ",\"time\":%lld", (long long)ts_ms);
    }

    char payload[1500]; // JSON 载荷缓冲（含 11 个阈值属性 + 9 个可选 time）
    int len = snprintf(payload, sizeof(payload),
        "{\"id\":\"%u\",\"version\":\"1.0\",\"params\":{"
        "\"heart_rate\":{\"value\":%d%s},\"spo2\":{\"value\":%d%s},"
        "\"systolic_pressure\":{\"value\":%d%s},\"diastolic_pressure\":{\"value\":%d%s},"
        "\"blood_glucose\":{\"value\":%d%s},\"step_count\":{\"value\":%d%s},"
        "\"body_temp\":{\"value\":%.1f%s},\"body_humidity\":{\"value\":%.1f%s},"
        "\"battery_percent\":{\"value\":%d%s},",
        s_msg_id,
        data->heart_rate, tbuf, data->spo2, tbuf,
        data->systolic_pressure, tbuf, data->diastolic_pressure, tbuf,
        data->blood_glucose, tbuf, data->step_count, tbuf,
        (double)data->body_temp, tbuf, (double)data->body_humidity, tbuf,
        (int)data->battery_percent, tbuf);

    /* 有变化才追加 sleep_minutes；没变化就不发，云端继续保留旧值 */
    if (len > 0 && len < (int)sizeof(payload) && with_sleep) {
        int n = snprintf(payload + len, sizeof(payload) - len,
                         "\"sleep_minutes\":{\"value\":%d},", data->sleep_minutes);
        if (n <= 0 || n >= (int)(sizeof(payload) - len))
            len = -1;
        else
            len += n;
    }

    /* 深睡时长不塞进主报文：OneNET 遇到物模型里没登记的新属性会整条丢弃
     * （历史上 ota_state 就是这么把体温/电量一起弄停更的）。
     * 单独发一条，失败了也只影响这个字段，不会连累体征数据。见 mqtt_publish_deep_sleep() */

    /* 阈值同步：网页/手表改完都靠这几个属性对齐 */
    if (len > 0 && len < (int)sizeof(payload)) {
        int n = snprintf(payload + len, sizeof(payload) - len,
            "\"hr_high\":{\"value\":%d},\"hr_low\":{\"value\":%d},\"spo2_low\":{\"value\":%d},"
            "\"sbp_high\":{\"value\":%d},\"sbp_low\":{\"value\":%d},"
            "\"dbp_high\":{\"value\":%d},\"dbp_low\":{\"value\":%d},"
            "\"temp_high\":{\"value\":%.1f},\"temp_low\":{\"value\":%.1f},"
            "\"bs_high\":{\"value\":%.1f},\"bs_low\":{\"value\":%.1f}}}",
            g_thresholds.hr_high, g_thresholds.hr_low, g_thresholds.spo2_low,
            g_thresholds.sbp_high, g_thresholds.sbp_low, g_thresholds.dbp_high, g_thresholds.dbp_low,
            (double)g_thresholds.temp_high, (double)g_thresholds.temp_low,
            (double)g_thresholds.bs_high, (double)g_thresholds.bs_low);
        if (n <= 0 || n >= (int)(sizeof(payload) - len))
            len = -1;
        else
            len += n;
    }

    /* OTA 状态不塞进主报文：它单独发一条。
     * 之前把它追加在主报文末尾，导致整条上报被平台丢弃（体温、电量全停更），
     * 拆开后主数据不会再被一个新属性连累。 */

    if (len > 0 && len < (int)sizeof(payload) && with_sleep)
        s_last_sleep_min = data->sleep_minutes;   /* 发出去以后才记录，失败下次还会重发 */

    bool ok = false;
    if (len > 0 && len < (int)sizeof(payload)) {
        ESP_LOGI("APP_DATA", // 打印关键数据便于串口联调
                 "hr=%d spo2=%d sbp=%d dbp=%d bg=%d step=%d sleep=%dmin temp=%.1f hum=%.1f bat=%d%%",
                 data->heart_rate, data->spo2, data->systolic_pressure, data->diastolic_pressure,
                 data->blood_glucose, data->step_count, data->sleep_minutes, (double)data->body_temp,
                 (double)data->body_humidity, (int)data->battery_percent);
        /* QoS=1：至少一次送达；平台按物模型校验，失败不会断连 */
        int msg_id_pub = esp_mqtt_client_publish(s_mqtt_client, IOT_TOPIC_POST, payload, 0, 1, 0);
        if (msg_id_pub < 0) {
            ESP_LOGE(TAG, "MQTT publish failed"); // 发布失败日志
        } else {
            ESP_LOGI(TAG, "属性上报成功 len=%d%s", len, (ts_ms > 0) ? "（补传）" : ""); // 发布成功日志
            ok = true;
        }

        if (ts_ms <= 0) {
            mqtt_publish_ota_state();   // 实时上报才带；补传不带，省一半流量
            mqtt_publish_deep_sleep(data->deep_sleep_minutes);  // 深睡时长单独一条，避免被平台丢弃时连累主数据
            mqtt_publish_blank_sec(lv_ui_get_auto_blank_sec()); // 自动息屏时长回传，供网页确认
            mqtt_publish_sleep_thr(lv_ui_get_sleep_thr_hours()); // 睡眠充足阈值，网页用它判断睡眠不足
            mqtt_publish_touch_wake(lv_ui_get_touch_wake());     // 触摸亮屏开关回传
            mqtt_publish_hr_smooth(Health_GetHrSmooth());      // 心率平滑强度回传
            mqtt_publish_int_prop("contact_dc", Health_GetContactDc());        // 佩戴灵敏度回传
            mqtt_publish_int_prop("hr_max", Health_GetHrMax());                // 心率上限回传
            mqtt_publish_int_prop("hr_min", Health_GetHrMin());                // 心率测量下限回传
            mqtt_publish_int_prop("green_drive", MAX30102_GetGreenDriveMa());  // 灯光强度回传
        }
    }

    return ok;
}

/** 采集 g_health / 步数 / 电量，打包成一帧上报数据 */
static void collect_report(IOT_Report_Data_t *r)
{
    memset(r, 0, sizeof(*r));
    r->heart_rate = g_health.heart_rate; // 心率
    r->spo2 = g_health.spo2; // 血氧
    /* 手动页“上报”过的血压优先（测量页清零不影响），否则用测量值 */
    r->systolic_pressure = s_manual_valid ? s_manual_sbp : g_health.systolic_bp; // 收缩压
    r->diastolic_pressure = s_manual_valid ? s_manual_dbp : g_health.diastolic_bp; // 舒张压
    r->step_count = (int)Health_GetStepsToday(); // 今日步数
    r->sleep_minutes = (int)lv_ui_get_sleep_minutes_today(); // 今日睡眠时长（睡眠页计时记录）
    r->deep_sleep_minutes = (int)(SLEEPSTAGE_GetDeepSec() / 60u); // 今日深睡时长（姿态判稳累计）
    r->battery_percent = Battery_GetPercent(); // 电量百分比
    /* 体温/湿度：测量有效才上报，无效填 0 */
    r->body_temp = g_health.temp_valid ? g_health.body_temp : 0.0f;
    r->body_humidity = g_health.hum_valid ? g_health.humidity : 0.0f;

    /* 血糖：内部 mmol/L，按 mg/dL 整数上报（1 mmol/L ≈ 18.018 mg/dL）
     * 手动页“上报”过的值优先，一直沿用 */
    float bs_mmol = (s_manual_bs > 0.0f) ? s_manual_bs : g_health.blood_sugar;
    int bg_mgdl = (int)(bs_mmol * 18.018f);
    if (bg_mgdl < 0) bg_mgdl = 0;
    if (bg_mgdl > 600) bg_mgdl = 600;
    r->blood_glucose = bg_mgdl;
}

/*
 * 周期上报任务
 *
 * 执行流程：
 * 1) 等待 WiFi 获取 IP（WIFI_CONNECTED_BIT）
 * 2) 生成华为云 MQTT 连接参数并建立 MQTTS 连接
 * 3) 等待 MQTT CONNECT 完成
 * 4) 每隔 IOT_REPORT_INTERVAL_MS 采样并发布一次
 */
/** FreeRTOS 任务：等 WiFi → MQTT 连接 → 周期组包上报 */
static void iot_report_task(void *pvParameters)
{
    (void)pvParameters; // 未使用参数
    s_report_task_h = xTaskGetCurrentTaskHandle(); /* 云端下发阈值后用它立即唤醒本任务 */
    /* 等待 WiFi 就绪（拿到 IP 或已放弃重连都会放行） */
    xEventGroupWaitBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT, pdFALSE, pdFALSE, portMAX_DELAY); // 阻塞等待 WiFi 就绪

#if IOT_USE_EMQX_BROKER
    /* 局域网 EMQX：匿名登录，不需要 token，也不用等 SNTP 校时（省掉最长 60 秒的开机等待） */
    char password[220] = "";
    ESP_LOGI(TAG, "联调模式：局域网 EMQX %s:%d（匿名）", IOT_SERVER, IOT_SERVER_PORT);
#else
    /* OneNET MQTT 三元组：clientId=设备名，username=产品ID，password=设备级 token
     * token 里的 et 必须是“当前真实时间”之后，所以先等 SNTP 校时完成（最多 60 秒） */
    for (int i = 0; i < 300 && time(NULL) < 1600000000; i++) {
        if (i == 0)
            ESP_LOGI(TAG, "等待 SNTP 校时（OneNET token 需要真实时间）…");
        vTaskDelay(pdMS_TO_TICKS(200));
    }

    char password[220];
    if (!onenet_build_token(password, sizeof(password))) {
        ESP_LOGE(TAG, "OneNET token 生成失败，上云中止");
        vTaskDelete(NULL);
        return;
    }
#endif

    char broker_uri[160]; // 接入地址
    snprintf(broker_uri, sizeof(broker_uri), "mqtt://%s:%d", IOT_SERVER, IOT_SERVER_PORT);

    ESP_LOGI(TAG, "MQTT connect: %s:%d", IOT_SERVER, IOT_SERVER_PORT);
    ESP_LOGI(TAG, "clientId=%s username=%s", IOT_DEVICE_NAME, IOT_PRODUCT_ID);

    esp_mqtt_client_config_t mqtt_cfg = { // MQTT 配置结构体
        .broker.address.uri = broker_uri, // mqtt://域名:1883
        .credentials.client_id = IOT_DEVICE_NAME, // clientId = 设备名称
        .credentials.username = IOT_MQTT_USERNAME, // 云端=产品ID；局域网 EMQX 匿名=NULL
        .credentials.authentication.password = password, // password = token（不是原始密钥）
        .session.keepalive = 120, // keepalive 秒数
        .buffer.size = 4096,      // 收 2000 字网页消息（单帧约 2KB），默认 1KB 会分片
#if IOT_USE_EMQX_BROKER
        /* 遗嘱（LWT）：设备异常掉线/断电时，由 broker 代发 retained 的离线状态。
         * 后端订阅 yihu/status/# 就能知道"这表失联了"，不用等超时。 */
        .session.last_will = {
            .topic = IOT_TOPIC_LOCAL_STATUS,
            .msg = "{\"online\":false,\"reason\":\"lwt\"}",
            .msg_len = 0,   /* 0 = 自动用 strlen */
            .qos = 1,
            .retain = 1,
        },
#endif
    };

    s_mqtt_client = esp_mqtt_client_init(&mqtt_cfg); // 创建 MQTT 客户端
    if (!s_mqtt_client) {
        ESP_LOGE(TAG, "MQTT 客户端初始化失败"); // 初始化失败日志
        vTaskDelete(NULL); // 删除当前任务
        return; // 终止任务执行
    }
    esp_mqtt_client_register_event(s_mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL); // 绑定事件回调
    esp_mqtt_client_start(s_mqtt_client); // 启动 MQTT 连接

    /* 等待 MQTT 连接成功（简单轮询；如需更优雅可换事件组/信号量） */
    while (!s_mqtt_connected) { // 循环等待连接建立
        vTaskDelay(pdMS_TO_TICKS(200)); // 每 200ms 检查一次
    }

    IOT_Report_Data_t report; // 上报数据结构体

    while (1) {
        /* 断网期间攒下的数据：联网后按原始时间戳逐条补传。
         * 400ms 一条（约 2.5 条/秒），别一下把免费额度和限流打满；
         * 补传优先于新采样，清完再回到正常节拍。 */
        if (s_mqtt_connected && iot_queue_count() > 0) {
            bool failed = false;
            for (int n = 0; n < 8 && s_mqtt_connected; n++) {   /* 一批最多 8 条 */
                IOT_QueuedReport q;
                if (!iot_queue_pop(&q)) {
                    break;
                }
                if (!mqtt_publish_property(&q.data, q.ts_ms)) {
                    iot_queue_push(&q.data, q.ts_ms);   /* 没发出去，放回去下次再试 */
                    failed = true;
                    break;
                }
                ESP_LOGI(TAG, "补传 1 条，缓存剩 %d", iot_queue_count());
                vTaskDelay(pdMS_TO_TICKS(400));
            }
            if (!failed) {
                continue;   /* 这批清完（或还有下一批）继续补，清空后再正常采样 */
            }
            vTaskDelay(pdMS_TO_TICKS(1000));   /* 发不出去：缓一缓，别原地打转 */
        }

        /* 每轮重新读一次间隔：界面/网页改了，下一轮就按新值等（不用重启） */
        uint32_t ms = s_report_interval_ms;
        if (ms < IOT_REPORT_SEC_MIN * 1000U)
            ms = IOT_REPORT_SEC_MIN * 1000U;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms));
        publish_prop_set_response(); // 先回属性设置响应，平台才不会判超时
        collect_report(&report); // 采集一帧数据

        if (s_mqtt_connected) {
            if (!mqtt_publish_property(&report, 0)) {
                iot_queue_push(&report, iot_now_ms());   /* 发失败也别丢 */
            }
        } else {
            /* 当前离线（掉线 / 用户关 WiFi）：连采集时间一起存起来，联网后补传 */
            iot_queue_push(&report, iot_now_ms());
            ESP_LOGI(TAG, "当前离线，缓存一帧（共 %d 条）", iot_queue_count());
        }
    }
}

/* ---- WiFi 扫描任务：esp_wifi 阻塞式扫描，结果写入 s_scan_ssid / s_scan_count ---- */
static void iot_wifi_scan_task(void *arg)
{
    (void)arg;
    s_wifi_scan_running = true;
    s_wifi_scan_done = false;
    s_scan_count = 0;

    wifi_scan_config_t scan_cfg = { 0 };
    scan_cfg.show_hidden = false;
    scan_cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    scan_cfg.scan_time.active.min = 100;
    scan_cfg.scan_time.active.max = 300;

    if (esp_wifi_scan_start(&scan_cfg, true) == ESP_OK) { // 阻塞直到扫描完成
        uint16_t n = 0;
        if (esp_wifi_scan_get_ap_num(&n) == ESP_OK) {
            if (n > IOT_WIFI_SCAN_MAX) n = IOT_WIFI_SCAN_MAX;
            for (uint16_t i = 0; i < n; i++) {
                wifi_ap_record_t ap;
                if (esp_wifi_scan_get_ap_record(&ap) == ESP_OK) {
                    /* ap.ssid 是 uint8_t[32]，可能正好占满而没有结尾 NUL；
                     * copy_cstr 按 33 字节容量拷，最多读 32 字节并补 '\0'，不会越界读。 */
                    copy_cstr(s_scan_ssid[i], sizeof(s_scan_ssid[i]), (const char *)ap.ssid);
                }
            }
            s_scan_count = (int)n;
        }
    }

    s_wifi_scan_done = true;
    s_wifi_scan_running = false;
    vTaskDelete(NULL);
}

void IOT_Wifi_ScanStart(void)
{
    if (s_wifi_scan_running)
        return;
    IOT_Wifi_Enable(true);   /* 开关关掉过 WiFi 时，扫描前先把它打开 */
    xTaskCreate(iot_wifi_scan_task, "wifiscan", 4096, NULL, 5, NULL);
}

bool IOT_Wifi_ScanDone(void) { return s_wifi_scan_done; }

int IOT_Wifi_ScanCount(void) { return s_scan_count; }

const char *IOT_Wifi_ScanSSID(int idx)
{
    if (idx < 0 || idx >= s_scan_count)
        return "";
    return s_scan_ssid[idx];
}

void IOT_Wifi_Connect(const char *ssid, const char *pass)
{
    if (ssid == NULL || ssid[0] == '\0')
        return;

    /* 手动连接取消槽位轮询，也不再报“未连接 WiFi” */
    s_boot_scan   = false;
    s_boot_slot   = 0;
    s_boot_failed = false;
    s_wifi_user_off = false;

    /* 记下目标，供断线回调/结果查询用 */
    copy_cstr(s_conn_target, sizeof(s_conn_target), ssid);
    if (pass == NULL)
        pass = "";
    copy_cstr(s_conn_pass, sizeof(s_conn_pass), pass);

    s_conn_state = IOT_WIFI_CONN_CONNECTING;
    s_conn_err   = IOT_WIFI_ERR_NONE;
    s_conn_try   = 0;
    s_conn_t0    = xTaskGetTickCount();

    bool was_started = s_wifi_started;

    if (!was_started) {
        /* 射频原来是关的：先写配置，等 STA_START 事件里再 connect
         *（esp_wifi_start() 之后马上 connect 有可能返回 NOT_STARTED） */
        wifi_apply_conn_config();
        s_conn_pending_start = true;
        IOT_Wifi_Enable(true);
        ESP_LOGI(TAG, "手动连接 %s（射频刚打开）", s_conn_target);
        return;
    }

    IOT_Wifi_Enable(true);

    wifi_apply_conn_config();
    s_wifi_retry_count = 0;
    s_wifi_connect_requested = true;

    /* 只有“确实连着某个 AP”时才需要先断开：esp_wifi_connect() 在已连接时是空操作，
     * 但 esp_wifi_disconnect() 在没连接时也返回 ESP_OK，而且不会发
     * WIFI_EVENT_STA_DISCONNECTED——原来直接拿返回值判断，扫描完（射频开着但没连）
     * 点连接就会一直等一个永远不会来的事件，最后 30 秒超时（就是“连不上”的原因）。
     * 所以先用 esp_wifi_sta_get_ap_info() 判断到底连没连。 */
    wifi_ap_record_t cur_ap;
    bool really_connected = (esp_wifi_sta_get_ap_info(&cur_ap) == ESP_OK);

    if (really_connected) {
        s_conn_switch = true;
        if (esp_wifi_disconnect() != ESP_OK) {
            s_conn_switch = false;
            wifi_conn_start();
        }
    } else {
        s_conn_switch = false;
        wifi_conn_start();
    }
    ESP_LOGI(TAG, "手动连接 %s（密码 %s，当前%s连接）", s_conn_target,
             s_conn_pass[0] ? "已填" : "空/开放", really_connected ? "已" : "未");
}

int IOT_Wifi_ConnectState(void)
{
    /* 一直没收到事件（驱动卡住 / 名字对但握手无响应）就判超时 */
    if (s_conn_state == IOT_WIFI_CONN_CONNECTING &&
        (xTaskGetTickCount() - s_conn_t0) > pdMS_TO_TICKS(WIFI_MANUAL_TIMEOUT_MS)) {
        s_conn_state = IOT_WIFI_CONN_FAIL;
        s_conn_err   = IOT_WIFI_ERR_TIMEOUT;
        s_wifi_connect_requested = false;
        ESP_LOGW(TAG, "连 %s 超时", s_conn_target);
        wifi_off_later();          /* 超时也算没网：关射频，开关回弹 */
    }
    return s_conn_state;
}

int IOT_Wifi_ConnectError(void) { return s_conn_err; }

void IOT_Wifi_ConnectReset(void)
{
    if (s_conn_state != IOT_WIFI_CONN_CONNECTING) {
        s_conn_state = IOT_WIFI_CONN_IDLE;
        s_conn_err   = IOT_WIFI_ERR_NONE;
    }
}

/* 按槽位轮询：第一个（prefer_slot 有配置就用它，否则 1→5 里第一个有配置的）试 2 次，
 * 其余每个试 1 次；全失败置失败标志（界面弹「未连接 WiFi」）并关射频。 */
void IOT_Wifi_AutoConnectFrom(int prefer_slot)
{
    IOT_Wifi_Enable(true);          /* 射频可能是关的 */

    s_boot_failed = false;
    s_boot_scan   = false;
    s_boot_slot   = 0;
    s_wifi_user_off = false;

    /* 走自动轮询时，手动连接的结果作废，别让配置页停在旧结果上 */
    if (s_conn_state != IOT_WIFI_CONN_CONNECTING) {
        s_conn_state = IOT_WIFI_CONN_IDLE;
        s_conn_err   = IOT_WIFI_ERR_NONE;
    }

    /* 排顺序：先“当前槽位”（有配置时），再 1→5 里的其它槽位 */
    char ssid[33];
    char pass[65];
    s_boot_order_n = 0;

    if (prefer_slot >= 1 && prefer_slot <= IOT_WIFI_SLOT_MAX &&
        IOT_Wifi_LoadSlot(prefer_slot, ssid, sizeof(ssid), pass, sizeof(pass)) && ssid[0] != '\0')
        s_boot_order[s_boot_order_n++] = prefer_slot;

    for (int s = 1; s <= IOT_WIFI_SLOT_MAX; s++) {
        if (s == prefer_slot)
            continue;
        if (IOT_Wifi_LoadSlot(s, ssid, sizeof(ssid), pass, sizeof(pass)) && ssid[0] != '\0')
            s_boot_order[s_boot_order_n++] = s;
    }

    if (s_boot_order_n > 0) {
        s_boot_order_pos = 0;
        if (wifi_try_slot(s_boot_order[0], s_boot_order[0]))  /* 第一个：试 2 次 */
            return;
    }

    ESP_LOGW(TAG, "没有任何已保存的 WiFi");
    s_boot_failed = true;           /* 界面据此弹「未连接 WiFi」 */
    if (s_wifi_event_group != NULL)
        xEventGroupSetBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT);
    wifi_off_later();
}

/* 开机用：从 1 号槽位开始按顺序轮询 */
void IOT_Wifi_AutoConnect(void)
{
    IOT_Wifi_AutoConnectFrom(1);
}

bool IOT_Wifi_BootFailed(void) { return s_boot_failed; }

void IOT_Wifi_ClearBootFailed(void) { s_boot_failed = false; }

bool IOT_Wifi_IsConnected(void)
{
    if (s_wifi_event_group == NULL)
        return false;
    return (xEventGroupGetBits(s_wifi_event_group) & WIFI_CONNECTED_BIT) != 0;
}

bool IOT_Wifi_IsEnabled(void) { return s_wifi_started; }

/* 开关页的 WiFi 总开关：关 = 断开并停射频，开 = 重新启动射频（连接仍由槽位触发） */
void IOT_Wifi_Enable(bool on)
{
    if (on == s_wifi_started)
        return;

    if (on) {
        esp_wifi_start();
        s_wifi_started = true;
        s_wifi_user_off = false;
    } else {
        /* 手动关掉：取消轮询，也别再弹「未连接 WiFi」 */
        s_boot_scan   = false;
        s_boot_slot   = 0;
        s_boot_failed = false;
        wifi_radio_off();
    }
}

/* 只断开连接、不关射频（开关页关闭时用得到） */
void IOT_Wifi_Disconnect(void)
{
    s_wifi_connect_requested = false;
    s_wifi_user_off = true;
    if (s_conn_state == IOT_WIFI_CONN_CONNECTING) {
        s_conn_state = IOT_WIFI_CONN_FAIL;
        s_conn_err   = IOT_WIFI_ERR_OTHER;
    }
    if (!s_wifi_started)
        return;
    esp_wifi_disconnect();
    if (s_wifi_event_group != NULL) {
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        xEventGroupSetBits(s_wifi_event_group, WIFI_WAIT_DONE_BIT);
    }
}

void IOT_Wifi_SaveSlot(int slot, const char *ssid, const char *pass)
{
    if (slot < 1 || slot > IOT_WIFI_SLOT_MAX)
        return;
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK)
        return;
    char k[16];
    snprintf(k, sizeof(k), "ssid%d", slot);
    nvs_set_str(h, k, ssid);
    snprintf(k, sizeof(k), "pass%d", slot);
    nvs_set_str(h, k, pass);
    nvs_commit(h);
    nvs_close(h);
}

bool IOT_Wifi_LoadSlot(int slot, char *ssid, size_t ssid_len, char *pass, size_t pass_len)
{
    if (slot < 1 || slot > IOT_WIFI_SLOT_MAX)
        return false;
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READONLY, &h) != ESP_OK)
        return false;
    char k[16];
    snprintf(k, sizeof(k), "ssid%d", slot);
    size_t len = ssid_len;
    esp_err_t e = nvs_get_str(h, k, ssid, &len);
    snprintf(k, sizeof(k), "pass%d", slot);
    size_t plen = pass_len;
    nvs_get_str(h, k, pass, &plen);
    nvs_close(h);
    return (e == ESP_OK);
}

/** 初始化网络栈、WiFi STA、创建周期上报任务 */
/* ---------------------- 上报间隔（配置页 / 网页都能改） ---------------------- */
static int iot_clamp_sec(int sec)
{
    if (sec < IOT_REPORT_SEC_MIN) sec = IOT_REPORT_SEC_MIN;
    if (sec > IOT_REPORT_SEC_MAX) sec = IOT_REPORT_SEC_MAX;
    return sec;
}

int IOT_GetReportIntervalSec(void)
{
    return (int)(s_report_interval_ms / 1000U);
}

void IOT_SetReportIntervalSec(int sec)
{
    sec = iot_clamp_sec(sec);
    s_report_interval_ms = (uint32_t)sec * 1000U;

    nvs_handle_t h;
    if (nvs_open(IOT_CFG_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, IOT_CFG_KEY_REP_SEC, sec);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "上报间隔改为 %d 秒", sec);
}

/* 开机读一次；没配过就用默认 5 秒 */
static void iot_load_report_interval(void)
{
    nvs_handle_t h;
    if (nvs_open(IOT_CFG_NS, NVS_READONLY, &h) != ESP_OK)
        return;
    int32_t sec = 0;
    if (nvs_get_i32(h, IOT_CFG_KEY_REP_SEC, &sec) == ESP_OK)
        s_report_interval_ms = (uint32_t)iot_clamp_sec((int)sec) * 1000U;
    nvs_close(h);
    ESP_LOGI(TAG, "上报间隔 %d 秒（NVS）", IOT_GetReportIntervalSec());
}

void IOT_Cloud_Init(void)
{
    /* 网络栈/事件循环必须先初始化，否则 WiFi/MQTT 无法正常工作 */
    ESP_ERROR_CHECK(esp_netif_init()); // 初始化网络接口栈
    ESP_ERROR_CHECK(esp_event_loop_create_default()); // 初始化默认事件循环
    iot_load_report_interval(); // 先读用户设的间隔，再起上报任务
    wifi_init_sta(); // 启动 WiFi STA 连接流程
    WebUp_Start();   // 手表自带的换壁纸网页（手机连同一 WiFi 后浏览器打开手表 IP）
    if (s_q_lock == NULL) {
        s_q_lock = xSemaphoreCreateMutex();   /* 上报缓存队列的互斥锁 */
    }
    /* 6KB：上报报文缓冲从 900 加到 1500（补传要带 time），栈也要跟着放宽 */
    xTaskCreate(iot_report_task, "iot_report", 6144, NULL, 5, NULL); // 创建上云任务
}

/** 立即采集 g_health/电池 并上报一帧（已连接时） */
void IOT_Cloud_Report_Now(void)
{
    IOT_Report_Data_t report; // 上报结构体
    collect_report(&report); // 与周期任务同一套采集逻辑

    if (s_mqtt_connected) {
        if (!mqtt_publish_property(&report, 0)) {
            iot_queue_push(&report, iot_now_ms());   /* 发失败也不丢 */
        }
    } else {
        iot_queue_push(&report, iot_now_ms());       /* 离线：存着，联网后补传 */
    }
}

/**
 * “患者身体指标”页点“上报”：保存血压/血糖并立即上报一帧。
 * 保存后周期上报一直沿用这两个值，直到下一次手动上报（网页上也就一直保持）。
 * 返回 true 表示当前已连上 OneNET，本次已发出。
 */
bool IOT_Cloud_SetVitals(int sbp, int dbp, float blood_sugar_mmol)
{
    if (sbp > 0) {
        s_manual_sbp = sbp;
        s_manual_dbp = (dbp > 0) ? dbp : s_manual_dbp;
        s_manual_valid = true;
        /* 同步到 g_health，手表各处显示与云端一致 */
        g_health.systolic_bp = s_manual_sbp;
        g_health.diastolic_bp = s_manual_dbp;
        g_health.bp_valid = true;
    }
    if (blood_sugar_mmol > 0.0f) {
        s_manual_bs = blood_sugar_mmol;
        g_health.blood_sugar = blood_sugar_mmol;
        g_health.bs_valid = true;
    }

    IOT_Cloud_Report_Now(); // 立即上报一帧（未连接时静默返回）
    return s_mqtt_connected;
}

/** 返回 MQTT 是否处于 CONNECTED 状态 */
bool IOT_Cloud_IsConnected(void)
{
    return s_mqtt_connected; // 返回 MQTT 当前连接状态
}
