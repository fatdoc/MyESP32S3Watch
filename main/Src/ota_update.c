/*
 * OneNET 远程升级 OTA（增值服务「OTA升级」）设备端实现
 *
 * 接口与实测可用的参考工程（oneNET-ota-f407）一致，走 fuse-ota 南向接口，
 * 80 端口明文 HTTP：
 *   1) POST /fuse-ota/{pid}/{dev}/version                     上报当前版本
 *   2) GET  /fuse-ota/{pid}/{dev}/check?type=2&version=x.x.x  检测升级任务
 *   3) GET  /fuse-ota/{pid}/{dev}/{tid}/download              下载升级包
 *   4) POST /fuse-ota/{pid}/{dev}/{tid}/status                上报进度 {"step":n}
 *
 * 注意：不要再走 ota.heclouds.com 的 ota/south 那套旧接口。新控制台的
 *       「远程升级」页面对应 fuse-ota，旧接口只会返回
 *       errno=4 "no effective token"，永远查不到任务。
 *
 * 线程模型：
 *   - OTA_CheckAsync()        -> ota_check_task（上报版本 + 查任务）
 *   - OTA_StartUpgradeAsync() -> ota_upgrade_task（esp_https_ota 下载写入）
 *   - UI 侧只轮询状态，不跨线程操作 LVGL
 */
#include "Inc/ota_update.h"
#include "Inc/iot_cloud.h"        /* IOT_PRODUCT_ID / IOT_DEVICE_NAME / IOT_PRODUCT_ACCESS_KEY */

#include "esp_http_client.h"      /* OTA 版本/任务/进度 HTTP 接口 */
#include "esp_https_ota.h"        /* 下载升级包并写 OTA 分区 */
#include "esp_app_desc.h"         /* esp_app_get_description */
#include "esp_ota_ops.h"          /* 回滚标记 */
#include "esp_log.h"
#include "esp_heap_caps.h"   /* 打印内部 RAM 最大空闲块，排查“内存不足” */
#include "cJSON.h"
#include "mbedtls/md.h"           /* HMAC-SHA1 生成 Authorization */
#include "mbedtls/base64.h"       /* 密钥 base64 解码、签名 base64 编码 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "ota";

/* ---------------- 接口定义 ---------------- */
#define OTA_API_HOST        IOT_OTA_API_HOST   /* 域名统一在 device_config.h 配置 */
#define OTA_API_PREFIX      "/fuse-ota/" IOT_PRODUCT_ID "/" IOT_DEVICE_NAME
#define OTA_TASK_TYPE_SOTA  2          /* 2 = MCU 应用固件（平台选“MCU软件”） */
#define OTA_TASK_TYPE_FOTA  1          /* 1 = 模组固件（平台选“模组固件”） */
#define OTA_HTTP_TIMEOUT_MS 15000

/* 平台返回码 */
#define OTA_CODE_OK         0
#define OTA_CODE_TYPE_ERR   12010      /* 任务类型不匹配：换另一个 type 再查 */
#define OTA_CODE_NOT_EXIST  12012      /* 没有升级任务 */

/* ---------------- 运行时状态（UI 轮询） ---------------- */
static volatile ota_check_state_t s_check_state = OTA_CHECK_IDLE;
static char  s_target[24];             /* 云端目标版本 */
static char  s_check_err[48];
static int   s_pkg_size;

static uint32_t s_tid;                 /* 升级任务 ID */
static char  s_md5[40];

static volatile ota_upgrade_state_t s_up_state = OTA_UPGRADE_IDLE;
static volatile int s_up_progress;
static char  s_up_err[48];

/* ---------------- 公共小工具 ---------------- */
static void set_check_error(const char *msg)
{
    snprintf(s_check_err, sizeof(s_check_err), "%s", msg ? msg : "检查失败");
}

static void set_upgrade_error(const char *msg)
{
    snprintf(s_up_err, sizeof(s_up_err), "%s", msg ? msg : "升级失败");
}

const char *OTA_CurrentVersion(void)
{
    const esp_app_desc_t *desc = esp_app_get_description();
    /* 正常情况下 desc 永远非空；取不到才退回占位版本，避免误报成某个真实版本 */
    return (desc != NULL && desc->version[0] != '\0') ? desc->version : "0.0.0";
}

/* 把 base64 里的 + / = 转成 %2B %2F %3D（Authorization 要求 URL 编码） */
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

/* 生成产品级 Authorization（res=products/{产品ID}，密钥=产品访问密钥） */
static bool ota_build_auth(char *out, size_t out_size)
{
    if (IOT_PRODUCT_ACCESS_KEY[0] == '\0') {
        set_check_error("未配置访问密钥");
        return false;
    }

    unsigned char key[64];
    size_t key_len = 0;
    if (mbedtls_base64_decode(key, sizeof(key), &key_len,
                              (const unsigned char *)IOT_PRODUCT_ACCESS_KEY,
                              strlen(IOT_PRODUCT_ACCESS_KEY)) != 0 || key_len == 0) {
        set_check_error("访问密钥无效");
        ESP_LOGE(TAG, "OTA 访问密钥 base64 解码失败");
        return false;
    }

    long et = (long)time(NULL) + 3600;   /* 有效期 1 小时 */
    char sf[180];
    snprintf(sf, sizeof(sf), "%ld\nsha1\nproducts/%s\n2018-10-31",
             et, IOT_PRODUCT_ID);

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
        set_check_error("签名失败");
        return false;
    }
    sign_b64[sign_len < sizeof(sign_b64) ? sign_len : (sizeof(sign_b64) - 1)] = '\0';

    char sign_esc[80];
    url_escape_b64((const char *)sign_b64, sign_esc, sizeof(sign_esc));

    snprintf(out, out_size,
             "version=2018-10-31&res=products%%2F%s&et=%ld&method=sha1&sign=%s",
             IOT_PRODUCT_ID, et, sign_esc);
    return true;
}

/* 简单 HTTP 请求：method 用 "GET"/"POST"；body 可为 NULL；响应写入 resp */
static bool ota_http(const char *method, const char *url, const char *auth,
                     const char *body, char *resp, size_t resp_size, int *status)
{
    bool ok = false;
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = OTA_HTTP_TIMEOUT_MS,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL)
        return false;

    if (auth != NULL)
        esp_http_client_set_header(cli, "Authorization", auth);
    if (body != NULL) {
        esp_http_client_set_method(cli, HTTP_METHOD_POST);
        esp_http_client_set_header(cli, "Content-Type", "application/json");
        esp_http_client_set_post_field(cli, body, (int)strlen(body));
    } else {
        esp_http_client_set_method(cli, HTTP_METHOD_GET);
    }

    esp_err_t err = esp_http_client_open(cli, body != NULL ? (int)strlen(body) : 0);
    if (err == ESP_OK && body != NULL) {
        /* 注意：esp_http_client_write 返回写入字节数，不是 ESP_OK，
         * 直接赋给 err 再比 ESP_OK 会让所有 POST 判定为失败 */
        int wlen = esp_http_client_write(cli, body, (int)strlen(body));
        if (wlen != (int)strlen(body)) {
            ESP_LOGW(TAG, "写入请求体失败: %d/%d", wlen, (int)strlen(body));
            err = ESP_FAIL;
        }
    }
    if (err == ESP_OK) {
        esp_http_client_fetch_headers(cli);   /* 先把响应头读掉 */
        if (status != NULL)
            *status = esp_http_client_get_status_code(cli);
        int total = 0;
        while (total < (int)resp_size - 1) {
            int r = esp_http_client_read(cli, resp + total, (int)resp_size - 1 - total);
            if (r <= 0)
                break;
            total += r;
        }
        resp[total] = '\0';
        ok = true;
    }

    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    return ok;
}

/* ---------------- 上报版本 ---------------- */
static void ota_report_version(const char *auth)
{
    char url[192];
    char body[128];
    char resp[256];
    int status = 0;

    snprintf(url, sizeof(url), "http://" OTA_API_HOST OTA_API_PREFIX "/version");
    snprintf(body, sizeof(body), "{\"s_version\":\"%s\",\"f_version\":\"%s\"}",
             OTA_CurrentVersion(), OTA_CurrentVersion());

    if (ota_http("POST", url, auth, body, resp, sizeof(resp), &status)) {
        ESP_LOGI(TAG, "上报版本 %s (HTTP %d): %s", OTA_CurrentVersion(), status, resp);
    } else {
        ESP_LOGW(TAG, "上报版本失败（不影响后续检查）");
    }
}

/* ---------------- 上报进度 / 状态 ---------------- */
static void ota_report_status(const char *auth, uint32_t tid, int step)
{
    char url[200];
    char body[32];
    char resp[192];
    int status = 0;

    snprintf(url, sizeof(url), "http://" OTA_API_HOST OTA_API_PREFIX "/%lu/status",
             (unsigned long)tid);
    snprintf(body, sizeof(body), "{\"step\":%d}", step);
    ota_http("POST", url, auth, body, resp, sizeof(resp), &status);
}

/* ---------------- 检查升级任务 ---------------- */
static void ota_check_task(void *arg)
{
    (void)arg;
    s_check_state = OTA_CHECK_RUNNING;
    s_target[0] = '\0';
    s_md5[0] = '\0';
    s_pkg_size = 0;
    s_tid = 0;
    s_check_err[0] = '\0';

    /* 刚连上 WiFi 时 SNTP 可能还没完成；Authorization 带 et 过期时间，
     * 时间不对会直接鉴权失败，所以先等系统时间有效（最多 10 秒） */
    for (int i = 0; i < 50 && time(NULL) < 1600000000; i++)
        vTaskDelay(pdMS_TO_TICKS(200));
    if (time(NULL) < 1600000000) {
        set_check_error("网络校时未完成");
        s_check_state = OTA_CHECK_FAILED;
        goto done;
    }

    char auth[240];
    if (!ota_build_auth(auth, sizeof(auth))) {
        s_check_state = OTA_CHECK_FAILED;
        goto done;
    }

    /* 先上报当前版本，平台「版本分布」和批量升级的下拉框都依赖它 */
    ota_report_version(auth);

    /* 先查 SOTA(type=2) 再查 FOTA(type=1)：控制台上传升级包时若选了
     * “模组固件”，平台下发的是 type=1 的任务，只查 type=2 会一直误判
     * 成“已是最新版本”。 */
    static char resp[1024];   /* 任务栈只有 8KB，放大数组放静态区 */
    static const int kTypes[] = { OTA_TASK_TYPE_SOTA, OTA_TASK_TYPE_FOTA };
    char url[240];
    int status = 0;
    int last_code = -1;
    bool task_found = false;
    bool any_http_ok = false;

    for (size_t ti = 0; ti < sizeof(kTypes) / sizeof(kTypes[0]); ti++) {
        snprintf(url, sizeof(url),
                 "http://" OTA_API_HOST OTA_API_PREFIX "/check?type=%d&version=%s",
                 kTypes[ti], OTA_CurrentVersion());

        if (!ota_http("GET", url, auth, NULL, resp, sizeof(resp), &status)) {
            ESP_LOGW(TAG, "check type=%d 网络请求失败", kTypes[ti]);
            continue;
        }
        any_http_ok = true;
        ESP_LOGI(TAG, "check type=%d 返回: %s", kTypes[ti], resp);

        cJSON *root = cJSON_Parse(resp);
        if (root == NULL) {
            last_code = -2;
            continue;
        }
        cJSON *j_code = cJSON_GetObjectItem(root, "code");
        int code = cJSON_IsNumber(j_code) ? j_code->valueint : -2;
        last_code = code;

        if (code == OTA_CODE_OK) {
            cJSON *data  = cJSON_GetObjectItem(root, "data");
            cJSON *j_tid = cJSON_IsObject(data) ? cJSON_GetObjectItem(data, "tid")    : NULL;
            cJSON *j_size = cJSON_IsObject(data) ? cJSON_GetObjectItem(data, "size")  : NULL;
            cJSON *j_tgt = cJSON_IsObject(data) ? cJSON_GetObjectItem(data, "target") : NULL;
            cJSON *j_md5 = cJSON_IsObject(data) ? cJSON_GetObjectItem(data, "md5")    : NULL;

            if (cJSON_IsNumber(j_tid) && j_tid->valuedouble > 0) {
                s_tid = (uint32_t)j_tid->valuedouble;
                s_pkg_size = cJSON_IsNumber(j_size) ? j_size->valueint : 0;
                if (cJSON_IsString(j_tgt) && j_tgt->valuestring != NULL)
                    snprintf(s_target, sizeof(s_target), "%s", j_tgt->valuestring);
                if (cJSON_IsString(j_md5) && j_md5->valuestring != NULL)
                    snprintf(s_md5, sizeof(s_md5), "%s", j_md5->valuestring);

                if (s_target[0] != '\0' && strcmp(s_target, OTA_CurrentVersion()) == 0) {
                    ESP_LOGW(TAG, "目标版本 %s 与当前版本相同，视为已是最新", s_target);
                    s_check_state = OTA_CHECK_UP_TO_DATE;
                } else {
                    ESP_LOGI(TAG, "发现升级任务 type=%d tid=%lu target=%s size=%d",
                             kTypes[ti], (unsigned long)s_tid, s_target, s_pkg_size);
                    s_check_state = OTA_CHECK_AVAILABLE;
                }
                task_found = true;
            } else {
                ESP_LOGW(TAG, "code=0 但没有 tid，响应异常");
                set_check_error("服务器响应异常");
                s_check_state = OTA_CHECK_FAILED;
                task_found = true;
            }
            cJSON_Delete(root);
            break;
        }

        cJSON_Delete(root);

        if (code == OTA_CODE_NOT_EXIST || code == OTA_CODE_TYPE_ERR) {
            continue;                 /* 无任务 / 类型不符：换下一个 type */
        }
        ESP_LOGW(TAG, "check 返回异常 code=%d", code);
        break;
    }

    if (task_found) {
        /* 已在循环内处理 */
    } else if (last_code == OTA_CODE_NOT_EXIST || last_code == OTA_CODE_TYPE_ERR) {
        s_check_state = OTA_CHECK_UP_TO_DATE;   /* 两个 type 都没有任务 */
    } else if (any_http_ok) {
        set_check_error("检查失败");
        s_check_state = OTA_CHECK_FAILED;
    } else {
        set_check_error("网络不可用");
        s_check_state = OTA_CHECK_FAILED;
    }

done:
    ESP_LOGI(TAG, "检查结束 state=%d target=%s tid=%lu",
             (int)s_check_state, s_target, (unsigned long)s_tid);
    vTaskDelete(NULL);
}

/* OTA 任务栈必须放在内部 RAM：esp_https_ota 写 flash 时会关缓存，
 * 栈在 PSRAM 里会直接崩。这里先看内部最大空闲块，不够就报清楚。
 * 10KB 是之前随手写的，实测 6KB 足够（HTTP 读 + flash 写）。 */
static bool ota_task_create(TaskFunction_t fn, const char *name, uint32_t stack, UBaseType_t prio)
{
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    ESP_LOGI(TAG, "创建 %s 任务：需要 %uB，内部最大空闲块 %uB",
             name, (unsigned)stack, (unsigned)largest);

    if (xTaskCreate(fn, name, stack, NULL, prio, NULL) == pdPASS) {
        return true;
    }

    /* 碎片导致大块申请失败时退一档（不低于 4KB） */
    uint32_t smaller = stack * 3 / 4;
    if (smaller >= 4096 && xTaskCreate(fn, name, smaller, NULL, prio, NULL) == pdPASS) {
        ESP_LOGW(TAG, "%s 栈降到 %uB 才创建成功（内部 RAM 碎片多）", name, (unsigned)smaller);
        return true;
    }

    ESP_LOGE(TAG, "%s 任务创建失败：最大空闲块只有 %uB", name, (unsigned)largest);
    return false;
}

bool OTA_CheckAsync(void)
{
    if (s_check_state == OTA_CHECK_RUNNING || s_up_state == OTA_UPGRADE_RUNNING)
        return false;
    s_check_state = OTA_CHECK_RUNNING;
    if (!ota_task_create(ota_check_task, "ota_check", 5120, 4)) {
        set_check_error("内存不足");
        s_check_state = OTA_CHECK_FAILED;
        return false;
    }
    return true;
}

/* ---------------- 下载并升级 ---------------- */
static char s_auth[240];   /* 下载阶段要复用 Authorization，esp_https_ota 的回调里取用 */

static esp_err_t ota_http_init_cb(esp_http_client_handle_t client)
{
    if (s_auth[0] != '\0')
        esp_http_client_set_header(client, "Authorization", s_auth);
    return ESP_OK;
}

static void ota_upgrade_task(void *arg)
{
    (void)arg;
    s_up_state = OTA_UPGRADE_RUNNING;
    s_up_progress = 0;
    s_up_err[0] = '\0';

    if (!ota_build_auth(s_auth, sizeof(s_auth))) {
        set_upgrade_error("鉴权失败");
        s_up_state = OTA_UPGRADE_FAILED;
        vTaskDelete(NULL);
        return;
    }

    char url[220];
    snprintf(url, sizeof(url), "http://" OTA_API_HOST OTA_API_PREFIX "/%lu/download",
             (unsigned long)s_tid);
    ESP_LOGI(TAG, "开始下载升级包: %s", url);

    esp_http_client_config_t http_cfg = {
        .url = url,
        .timeout_ms = 30000,
        .keep_alive_enable = true,
        .buffer_size = 4096,
    };
    esp_https_ota_config_t ota_cfg = {
        .http_config = &http_cfg,
        .http_client_init_cb = ota_http_init_cb,   /* 补 Authorization，否则下载 401 */
    };

    esp_https_ota_handle_t handle = NULL;
    esp_err_t err = esp_https_ota_begin(&ota_cfg, &handle);
    if (err != ESP_OK || handle == NULL) {
        ESP_LOGE(TAG, "esp_https_ota_begin failed: %s", esp_err_to_name(err));
        set_upgrade_error("下载失败");
        s_up_state = OTA_UPGRADE_FAILED;
        vTaskDelete(NULL);
        return;
    }

    int total = esp_https_ota_get_image_size(handle);
    if (total <= 0)
        total = s_pkg_size;

    while (1) {
        err = esp_https_ota_perform(handle);
        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS)
            break;

        int read = esp_https_ota_get_image_len_read(handle);
        int pct = (total > 0) ? (int)(((int64_t)read * 100) / total) : 0;
        if (pct > 100) pct = 100;
        if (pct > s_up_progress)
            s_up_progress = pct;
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    bool complete = esp_https_ota_is_complete_data_received(handle);
    if (err != ESP_OK || !complete) {
        ESP_LOGE(TAG, "下载失败: %s", esp_err_to_name(err));
        esp_https_ota_abort(handle);
        set_upgrade_error("下载失败");
        s_up_state = OTA_UPGRADE_FAILED;
        vTaskDelete(NULL);
        return;
    }

    err = esp_https_ota_finish(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_https_ota_finish failed: %s", esp_err_to_name(err));
        set_upgrade_error("写入失败");
        s_up_state = OTA_UPGRADE_FAILED;
        vTaskDelete(NULL);
        return;
    }

    s_up_progress = 100;
    ESP_LOGI(TAG, "升级包写入完成，准备重启");

    ota_report_status(s_auth, s_tid, 100);   /* 平台据此判定下载/升级完成 */
    s_up_state = OTA_UPGRADE_DONE;

    vTaskDelay(pdMS_TO_TICKS(1500));   /* 给界面留出“升级完成”的提示时间 */
    esp_restart();
    vTaskDelete(NULL);
}

bool OTA_StartUpgradeAsync(void)
{
    if (s_check_state != OTA_CHECK_AVAILABLE || s_tid == 0)
        return false;
    if (s_up_state == OTA_UPGRADE_RUNNING)
        return false;
    s_up_state = OTA_UPGRADE_RUNNING;
    s_up_progress = 0;
    if (!ota_task_create(ota_upgrade_task, "ota_upgrade", 6144, 5)) {
        set_upgrade_error("内存不足");
        s_up_state = OTA_UPGRADE_FAILED;
        return false;
    }
    return true;
}

/* ---------------- 状态读取 / 复位 ---------------- */
ota_check_state_t OTA_CheckState(void) { return s_check_state; }
const char *OTA_CheckTargetVersion(void) { return s_target; }
int OTA_CheckSize(void) { return s_pkg_size; }
const char *OTA_CheckError(void) { return s_check_err; }
void OTA_CheckReset(void) { s_check_state = OTA_CHECK_IDLE; }

ota_upgrade_state_t OTA_UpgradeState(void) { return s_up_state; }
int OTA_UpgradeProgress(void) { return s_up_progress; }
const char *OTA_UpgradeError(void) { return s_up_err; }
void OTA_UpgradeReset(void) { s_up_state = OTA_UPGRADE_IDLE; }

void OTA_Init(void)
{
    /* 启用了回滚时，新固件跑起来后要主动标记有效，否则下次重启会回滚 */
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (running != NULL && esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK)
            ESP_LOGI(TAG, "新固件已标记为有效");
    }
    ESP_LOGI(TAG, "当前固件版本: %s", OTA_CurrentVersion());
    ESP_LOGI(TAG, "OTA 接口: http://%s" OTA_API_PREFIX, OTA_API_HOST);
}
