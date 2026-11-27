/*
 * 首页壁纸 + 文字颜色
 *
 * 图片格式约定（网页端用 Canvas 转好再上传）：
 *   240 x 280 像素，RGB565 小端，裸数据，共 240*280*2 = 134400 字节
 *   不加文件头、不做压缩，手表收到直接当成 LVGL 图像描述符的数据区
 *
 * 为什么不用 JPG/PNG：本工程没开 LVGL 的 PNG/JPEG 解码器，
 * 解码一张 240x280 的图要额外 ~60KB Flash + 解码缓冲，不如让浏览器转好。
 *
 * 内存：134400 字节放 PSRAM（CONFIG_SPIRAM=y），不占内部 RAM。
 * 线程：下载在独立任务里跑，真正改 UI 放在 lv_timer 回调里做，
 *       避免跨任务操作 LVGL。
 */
#include "Inc/wallpaper.h"
#include "gui_guider.h"

#include "esp_http_client.h"
#include "esp_crt_bundle.h"     /* HTTPS 直链（图床/对象存储通常是 https） */
#include "esp_heap_caps.h"
#include "esp_spiffs.h"         /* 壁纸落盘：storage 分区 */
#include "nvs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "wallpaper";

#define WP_W 240
#define WP_H 280
#define WP_BYTES (WP_W * WP_H * 2)

static uint8_t       *s_buf;          /* PSRAM 里的像素数据 */
static lv_image_dsc_t s_dsc;
static volatile bool  s_busy;
static bool           s_ready;        /* s_dsc 已初始化 */
static volatile bool     s_color_pending;
static volatile uint32_t s_pending_color;
static volatile bool     s_force_redraw;   /* 同一块 dsc 换了像素，需要强制重绘 */

/* 持久化：NVS 里只存“字体颜色”和“壁纸直链”，图片本身不落盘（134KB 放不进 NVS），
 * 开机后按 URL 重新下载。这样不用改分区表，也能“重启不丢”。 */
static uint32_t s_cur_color;
static bool     s_has_color;
#define WP_NVS_NS "wp"

/* ---------------- LVGL 线程侧：套用壁纸 / 改字色 ---------------- */

static void wp_apply_dsc(void)
{
    if (!s_ready || guider_ui.Home == NULL || !lv_obj_is_valid(guider_ui.Home))
        return;
    lv_obj_set_style_bg_image_src(guider_ui.Home, &s_dsc, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_image_opa(guider_ui.Home, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_invalidate(guider_ui.Home);
    ESP_LOGI(TAG, "首页壁纸已更新");
}

/* 递归给首页所有“看得见的东西”统一改色。
 *
 * 首页的文字分两种控件，之前只处理了第一种，所以只有时钟变色：
 *   1) label        —— 时钟 Home_digital_clock_1
 *   2) spangroup    —— 日期、星期、电量百分比、温度、湿度，都是 span 拼的，
 *                      必须逐个 span 改样式再 refr_mode，改控件本身没用
 * 图标（WiFi / 电池）是单色 + alpha 蒙版，用 image_recolor 上色。 */
static void wp_set_color_rec(lv_obj_t *obj, lv_color_t c)
{
    uint32_t cnt = lv_obj_get_child_count(obj);
    for (uint32_t i = 0; i < cnt; i++) {
        lv_obj_t *ch = lv_obj_get_child(obj, i);
        if (ch == NULL)
            continue;

        if (lv_obj_check_type(ch, &lv_label_class)) {
            lv_obj_set_style_text_color(ch, c, LV_PART_MAIN | LV_STATE_DEFAULT);
        } else if (lv_obj_check_type(ch, &lv_spangroup_class)) {
            uint32_t sn = lv_spangroup_get_span_count(ch);
            for (uint32_t k = 0; k < sn; k++) {
                lv_span_t *sp = lv_spangroup_get_child(ch, (int32_t)k);
                if (sp != NULL)
                    lv_style_set_text_color(lv_span_get_style(sp), c);
            }
            lv_spangroup_refr_mode(ch);
        } else if (lv_obj_check_type(ch, &lv_image_class)) {
            lv_obj_set_style_image_recolor(ch, c, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_image_recolor_opa(ch, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        }

        wp_set_color_rec(ch, c);
    }
}

static void wp_cfg_save_color(uint32_t rgb)
{
    nvs_handle_t h;
    if (nvs_open(WP_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u32(h, "color", rgb);
        nvs_set_u8(h, "has", 1);
        nvs_commit(h);
        nvs_close(h);
    }
}

void Wallpaper_SetTextColor(uint32_t rgb)
{
    /* 只在 LVGL 线程里改样式：这里只登记，timer 里真正执行 */
    s_pending_color = rgb;
    s_color_pending = true;
    wp_cfg_save_color(rgb);
}

/* 每秒查一次有没有待套用的图 / 待改的字色 */
static void wp_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (guider_ui.Home == NULL || !lv_obj_is_valid(guider_ui.Home))
        return;

    bool rebuilt = false;

    if (s_force_redraw) {
        s_force_redraw = false;
        lv_obj_invalidate(guider_ui.Home);
        ESP_LOGI(TAG, "壁纸像素已更新，重绘首页");
    }

    /* 切页会重建界面，样式被冲掉：每秒比一次指针，发现被冲就重新套上 */
    if (s_ready) {
        const void *cur = lv_obj_get_style_bg_image_src(guider_ui.Home, LV_PART_MAIN);
        if (cur != (const void *)&s_dsc) {
            wp_apply_dsc();
            rebuilt = true;
        }
    }

    if (s_color_pending) {
        s_color_pending = false;
        s_cur_color = s_pending_color;
        s_has_color = true;
        wp_set_color_rec(guider_ui.Home, lv_color_hex(s_pending_color));
        lv_obj_invalidate(guider_ui.Home);
        ESP_LOGI(TAG, "首页文字颜色 -> #%06lX", (unsigned long)s_pending_color);
    } else if (rebuilt && s_has_color) {
        /* 屏幕被重建过，label 是新对象，颜色跟着补一次 */
        wp_set_color_rec(guider_ui.Home, lv_color_hex(s_cur_color));
        lv_obj_invalidate(guider_ui.Home);
    } else if (s_has_color && guider_ui.Home_digital_clock_1 != NULL &&
               lv_obj_is_valid(guider_ui.Home_digital_clock_1)) {
        /* 兜底：拿时钟当探针，发现颜色被别的路径刷回设计稿默认值就整体补一次 */
        lv_color_t cur = lv_obj_get_style_text_color(guider_ui.Home_digital_clock_1, LV_PART_MAIN);
        if (!lv_color_eq(cur, lv_color_hex(s_cur_color))) {
            wp_set_color_rec(guider_ui.Home, lv_color_hex(s_cur_color));
            lv_obj_invalidate(guider_ui.Home);
            ESP_LOGI(TAG, "首页文字颜色被重置，已补回 #%06lX", (unsigned long)s_cur_color);
        }
    }
}

/* ---------------- 切页立即重套（避免闪默认图） ---------------- */

/* 必须在 LVGL 线程里、新屏渲染之前调用（nav_to 建完屏就调）。
 * 直接用同步调用，不能走 lv_async_call：异步会排到下一轮 handler，
 * 而本轮结束就已经把默认壁纸画出来了，正好闪一帧。 */
void Wallpaper_ApplyNow(void)
{
    if (guider_ui.Home == NULL || !lv_obj_is_valid(guider_ui.Home))
        return;

    if (s_ready) {
        lv_obj_set_style_bg_image_src(guider_ui.Home, &s_dsc, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_image_opa(guider_ui.Home, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    if (s_has_color)
        wp_set_color_rec(guider_ui.Home, lv_color_hex(s_cur_color));
    lv_obj_invalidate(guider_ui.Home);
}

void Wallpaper_OnPageChanged(void)
{
    Wallpaper_ApplyNow();
}

/* ---------------- Flash 落盘（SPIFFS: storage 分区） ---------------- */

#define WP_MOUNT  "/spiffs"
#define WP_FILE   WP_MOUNT "/wp.bin"
#define WP_PART   "storage"

static bool s_fs_ok;

static bool wp_fs_mount(void)
{
    if (s_fs_ok)
        return true;

    esp_vfs_spiffs_conf_t conf = {
        .base_path = WP_MOUNT,
        .partition_label = WP_PART,
        .max_files = 4,
        .format_if_mount_failed = true,   /* 首次是空分区，自动格式化，不用手动配 */
    };
    esp_err_t err = esp_vfs_spiffs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "挂载 %s 失败: %s（分区表里有没有 storage？）", WP_PART, esp_err_to_name(err));
        return false;
    }
    size_t total = 0, used = 0;
    if (esp_spiffs_info(WP_PART, &total, &used) == ESP_OK)
        ESP_LOGI(TAG, "storage 已挂载: %u/%u 字节", (unsigned)used, (unsigned)total);
    s_fs_ok = true;
    return true;
}

static void wp_build_dsc(void)
{
    if (s_ready)
        return;
    memset(&s_dsc, 0, sizeof(s_dsc));
    s_dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
    s_dsc.header.cf     = LV_COLOR_FORMAT_RGB565;
    s_dsc.header.w      = WP_W;
    s_dsc.header.h      = WP_H;
    s_dsc.header.stride = WP_W * 2;
    s_dsc.data_size     = WP_BYTES;
    s_dsc.data          = s_buf;
    s_ready = true;
}

/* 把 PSRAM 里的像素写进 Flash，开机直接读，不再依赖网络 */
static void wp_fs_save(const uint8_t *data)
{
    if (data == NULL || !wp_fs_mount())
        return;
    FILE *f = fopen(WP_FILE, "wb");
    if (f == NULL) {
        ESP_LOGE(TAG, "打开 %s 失败", WP_FILE);
        return;
    }
    size_t n = fwrite(data, 1, WP_BYTES, f);
    fclose(f);
    ESP_LOGI(TAG, "壁纸已写入 Flash（%u 字节）", (unsigned)n);
}

static bool wp_fs_load(void)
{
    if (!wp_fs_mount())
        return false;

    FILE *f = fopen(WP_FILE, "rb");
    if (f == NULL)
        return false;                       /* 还没存过 */

    if (s_buf == NULL) {
        s_buf = (uint8_t *)heap_caps_malloc(WP_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_buf == NULL)
            s_buf = (uint8_t *)malloc(WP_BYTES);
    }
    if (s_buf == NULL) {
        fclose(f);
        return false;
    }

    size_t n = fread(s_buf, 1, WP_BYTES, f);
    fclose(f);
    if (n != WP_BYTES) {
        ESP_LOGW(TAG, "Flash 里的壁纸不完整（%u/%d），忽略", (unsigned)n, WP_BYTES);
        return false;
    }
    wp_build_dsc();
    ESP_LOGI(TAG, "已从 Flash 载入壁纸（%u 字节）", (unsigned)n);
    return true;
}

/* ---------------- 下载任务 ---------------- */

static void wp_download_task(void *arg)
{
    char *url = (char *)arg;

    if (s_buf == NULL) {
        s_buf = (uint8_t *)heap_caps_malloc(WP_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_buf == NULL)
            s_buf = (uint8_t *)malloc(WP_BYTES);   /* 没 PSRAM 时退回内部 RAM（可能失败） */
        if (s_buf == NULL) {
            ESP_LOGE(TAG, "申请 %d 字节失败，壁纸太大", WP_BYTES);
            goto out;
        }
    }

    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 20000,
        .buffer_size = 4096,
        .keep_alive_enable = true,
        .crt_bundle_attach = esp_crt_bundle_attach,   /* 直链可能是 https */
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL)
        goto out;

    if (esp_http_client_open(cli, 0) != ESP_OK) {
        ESP_LOGE(TAG, "连接壁纸地址失败: %s", url);
        esp_http_client_cleanup(cli);
        goto out;
    }
    int content_len = esp_http_client_fetch_headers(cli);
    if (esp_http_client_get_status_code(cli) != 200) {
        ESP_LOGE(TAG, "壁纸下载 HTTP %d", esp_http_client_get_status_code(cli));
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        goto out;
    }
    if (content_len > 0 && content_len != WP_BYTES) {
        ESP_LOGE(TAG, "壁纸尺寸不对: %d 字节，应为 %d", content_len, WP_BYTES);
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        goto out;
    }

    int got = 0;
    while (got < WP_BYTES) {
        int n = esp_http_client_read(cli, (char *)s_buf + got, WP_BYTES - got);
        if (n <= 0)
            break;
        got += n;
    }
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);

    if (got != WP_BYTES) {
        ESP_LOGE(TAG, "壁纸数据不完整: %d/%d", got, WP_BYTES);
        goto out;
    }

    wp_build_dsc();
    wp_fs_save(s_buf);        /* 落盘：以后开机直接读 Flash，不依赖网络 */
    ESP_LOGI(TAG, "壁纸下载完成 %d 字节", got);

out:
    free(url);
    s_busy = false;
    vTaskDelete(NULL);
}

bool Wallpaper_StartDownload(const char *url)
{
    if (url == NULL || url[0] == '\0' || s_busy)
        return false;

    char *copy = strdup(url);
    if (copy == NULL)
        return false;

    s_busy = true;
    if (xTaskCreate(wp_download_task, "wp_dl", 6144, copy, 4, NULL) != pdPASS) {
        free(copy);
        s_busy = false;
        return false;
    }
    return true;
}

bool Wallpaper_HasCustom(void)
{
    return s_ready;
}

/* 当前首页文字/图标颜色；没设置过就返回设计稿的黑色。
 * patch_home() 重建首页时用它，避免先刷成黑色再被改回来（会闪一下）。 */
uint32_t Wallpaper_TextColor(void)
{
    return s_has_color ? s_cur_color : 0x000000;
}

/* ---------------- 给 web_up 用：手机上传通道 ---------------- */

uint8_t *Wallpaper_UploadBuffer(void)
{
    if (s_buf == NULL) {
        s_buf = (uint8_t *)heap_caps_malloc(WP_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_buf == NULL)
            s_buf = (uint8_t *)malloc(WP_BYTES);
    }
    return s_buf;
}

bool Wallpaper_CommitUpload(void)
{
    if (s_buf == NULL)
        return false;
    wp_build_dsc();
    wp_fs_save(s_buf);      /* 落盘 */
    s_force_redraw = true;  /* 图片换了但 dsc 指针没变，得强制重绘一次 */
    return true;
}

void Wallpaper_Init(void)
{
    lv_timer_create(wp_timer_cb, 1000, NULL);

    /* 恢复字体颜色（NVS）和壁纸（storage 分区里的 wp.bin） */
    nvs_handle_t h;
    if (nvs_open(WP_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t has = 0;
        if (nvs_get_u8(h, "has", &has) == ESP_OK && has) {
            uint32_t rgb = 0;
            if (nvs_get_u32(h, "color", &rgb) == ESP_OK) {
                /* 立刻置为“当前颜色”，这样紧跟着的首次 patch_home() 就能用上，
                 * 不用等 1 秒定时器（否则开机会先闪一帧黑色文字） */
                s_cur_color = rgb;
                s_has_color = true;
                s_pending_color = rgb;
                s_color_pending = true;
            }
        }
        nvs_close(h);
    }

    ESP_LOGI(TAG, "壁纸模块就绪（%dx%d RGB565，%d 字节）", WP_W, WP_H, WP_BYTES);

    /* Flash 里有壁纸就直接用，完全不依赖网络；没有才等联网按直链下载 */
    wp_fs_load();
}

