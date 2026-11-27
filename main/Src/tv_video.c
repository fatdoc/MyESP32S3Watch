/*
 * 小电视：横屏摆件（全屏动态壁纸 + 中间一行时间）
 *
 * 横屏怎么做的：
 *   1) lv_display_set_rotation(90) 让 LVGL 按 280×240 排版（它不转像素）；
 *   2) lv_port.c 的 disp_flush 里用 lv_draw_sw_rotate 把像素转 90° 再交给
 *      LCD_BlitRGB565 —— 地址窗口仍是竖屏那套已验证的（含 +20 硬件偏移），不会错位；
 *   3) 触摸坐标 LVGL 会按 rotation 换算，但面板物理高 284、逻辑高 240 差 40px，
 *      在 touch_read_cb 里补回来。
 *
 *   为什么不逐个对象转（lv_obj_set_style_transform_rotation）：
 *   那样每次绘制都要向 LVGL 堆申请 layer 缓冲，而本工程 LV_MEM_SIZE 只有 64KB，
 *   标签框 64×64 装 24px 的字还会溢出把 TLSF 堆写坏 → malloc 死循环 → 看门狗重启。
 *   实测踩过一次（进小电视后长按就卡死），所以整页只做一次整屏旋转，不碰对象 transform。
 *
 * 资源：jpeg 48KB×2 + rgb565 134KB×2 ≈ 364KB PSRAM，必须 16 字节对齐。
 */

#include "Inc/tv_video.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "esp_vfs.h"
#include "esp_jpeg_dec.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "nvs.h"
#include "nvs_flash.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static const char *TAG = "tv";

/* ---------------- 尺寸 / 排版 ---------------- */

#define SCR_W 280           /* 横屏逻辑宽 */
#define SCR_H 240           /* 横屏逻辑高 */

/* 横屏方向由运行期的 s_flip 决定：false=90°（右倒着看）、true=270°（左倒着看），
 * 网页「倒转画面」按钮切换，存 NVS。 */

#define TV_MOUNT "/spiffs"
#define TV_PART  "storage"
#define TV_MAX_ITEMS 24      /* 播放列表上限 */

/* 手机推送模式的双槽：和播放列表的 tv<数字>.bin 完全分开 */
#define TV_LIVE_A  "tvlive_a.bin"
#define TV_LIVE_B  "tvlive_b.bin"

#define JPEG_BUF_BYTES  (48 * 1024)
#define RGB_BUF_BYTES   (SCR_W * SCR_H * 2)

LV_FONT_DECLARE(lv_font_montserrat_32)   /* 和首页时钟同款字号 */

/* ---------------- MJP1 头（与转换脚本一致） ---------------- */

typedef struct __attribute__((packed)) {
    char     magic[4];      /* "MJP1" */
    uint16_t version;
    uint16_t headerSize;
    uint16_t width;
    uint16_t height;
    uint16_t fpsTimes100;
    uint16_t pixelFormat;
    uint32_t frameCount;
    uint32_t maxFrameBytes;
    uint32_t payloadCrc32;
    uint32_t reserved;
} tv_hdr_t;

/* ---------------- 运行时状态 ---------------- */

static volatile bool s_active;
static volatile bool s_stop_req;
static volatile bool s_task_run;   /* 读帧任务是否在跑（导入壁纸时要先停它） */

static uint8_t *s_jpeg_buf[2];
static uint8_t *s_rgb_buf[2];
static volatile int  s_ready_slot;
static volatile bool s_frame_pending;

static tv_hdr_t  s_hdr;
static uint32_t  s_frame_interval_ms;

/* 播放列表：storage 里所有 tv<数字>.bin，按数字顺序播 */
static char s_list[TV_MAX_ITEMS][20];
static int  s_list_n;

/* 自动轮播开关：默认关（只播第一张，循环它自己），手机网页打开才换片。
 * 存 NVS 的 tvcfg/rotate，掉电保留。 */
static bool s_auto_rotate;
static bool s_cfg_loaded;

/* 画面倒转：默认关（90° 横屏，右倒着看）；开 = 270°（左倒着看）。存 tvcfg/flip。 */
static bool s_flip;

/* 网页切方向时只置这个请求位，真正的旋转在 LVGL 定时器里做（见 tv_tick_cb）：
 * LVGL 不是线程安全的，HTTP 任务里直接 set_rotation/refr_now 会和主循环抢绘制状态。
 * -1 = 没有请求 */
static volatile int s_flip_req = -1;

/* 守护用：任务最近一次出帧的时刻、正在等重启的标记、连续重启次数 */
static volatile uint32_t s_last_frame_ms;
static TaskHandle_t      s_task_h;            /* 读帧任务句柄：卡死时可以强杀 */
static uint32_t          s_restart_ms;
static int               s_restart_cnt;
static volatile bool     s_media_ok = true;   /* 列表里有能播的壁纸；false 时守护不再重启 */
static bool              s_guard_giveup;      /* 重启 5 次仍失败：别再折腾了 */

/* 手机推送模式：-1 = 播放列表；0/1 = 正在播 A/B 槽 */
static volatile int      s_live_slot = -1;
static volatile uint32_t s_frame_pos;         /* 当前这一段播到第几帧 */
static volatile uint32_t s_frame_total;       /* 当前这一段一共几帧 */

/* 推送槽的数据放 PSRAM：写 storage 会关 Flash cache，推送期间界面/视频会卡。
 * 两槽按需分配，复用到单张最大 2MB；典型壁纸 0.3~0.9MB，总共约 1~2MB PSRAM。 */
#define TV_LIVE_MAX_BYTES (2u * 1024u * 1024u)
static uint8_t * volatile s_live_buf[2];       /* 播放任务和 HTTP 任务都会读 */
static uint32_t          s_live_cap[2];        /* 已分配字节 */
static volatile uint32_t s_live_len[2];        /* Commit 后有效长度 */
static uint32_t          s_live_wlen[2];       /* 本次写入进度 */
static volatile bool     s_live_writing[2];
static volatile int      s_playing_live = -1;  /* 播放器当前正在从哪个槽读（防边写边读） */

static lv_obj_t       *s_root;
static lv_obj_t       *s_img;
static lv_obj_t       *s_time;
static lv_obj_t       *s_time_sh;
static lv_timer_t     *s_timer;
static lv_timer_t     *s_clock;
static lv_timer_t     *s_guard;     /* 播放器守护（每秒查一次） */
static lv_image_dsc_t  s_dsc;

/* ---------------- 文件系统 ---------------- */

static bool s_fs_ready;

static void tv_fs_mount(void)
{
    if (s_fs_ready)
        return;
    esp_vfs_spiffs_conf_t conf = {
        .base_path = TV_MOUNT,
        .partition_label = TV_PART,
        .max_files = 4,
        .format_if_mount_failed = true,
    };
    esp_err_t err = esp_vfs_spiffs_register(&conf);
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE)
        s_fs_ready = true;
    else
        ESP_LOGE(TAG, "挂载 storage 失败: %s", esp_err_to_name(err));
}

/* ---------------- 配置（NVS） ---------------- */

#define TV_NVS_NS "tvcfg"

static void tv_cfg_load(void)
{
    s_cfg_loaded = true;

    nvs_handle_t h;
    if (nvs_open(TV_NVS_NS, NVS_READONLY, &h) != ESP_OK)
        return;                       /* NVS 还没初始化就用默认值（关） */

    uint8_t v = 0;
    if (nvs_get_u8(h, "rotate", &v) == ESP_OK)
        s_auto_rotate = (v != 0);
    if (nvs_get_u8(h, "flip", &v) == ESP_OK)
        s_flip = (v != 0);
    nvs_close(h);
}

static void tv_cfg_save_bool(const char *key, bool on)
{
    nvs_handle_t h;
    if (nvs_open(TV_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "NVS 不可用，%s 只在本次开机有效", key);
        return;
    }
    nvs_set_u8(h, key, on ? 1 : 0);
    nvs_commit(h);
    nvs_close(h);
}

static bool tv_start_task(void);   /* 定义在下面「守护」那一节 */
static void tv_apply_rotation(bool flip);   /* 定义在「界面」那一节 */

void TV_LiveMode(int slot)
{
    s_live_slot = (slot >= 0) ? (slot & 1) : -1;
    s_media_ok  = true;          /* 推模式不依赖播放列表 */
    s_restart_ms = 0;
    s_guard_giveup = false;

    /* 之前因为「没有壁纸」退出了任务的话，这里把它拉起来 */
    if (s_active && !s_task_run) {
        s_stop_req = false;
        tv_start_task();
    }
    ESP_LOGI(TAG, "推送模式：%s", s_live_slot < 0 ? "关（回到播放列表）"
                                  : (s_live_slot ? "B 槽" : "A 槽"));
}

/* ---------- 推送槽缓冲（PSRAM） ---------- */

bool TV_LiveSlotBegin(int slot, uint32_t bytes)
{
    if (slot < 0 || slot > 1 || bytes < 64 || bytes > TV_LIVE_MAX_BYTES)
        return false;
    if (s_live_writing[slot])
        return false;
    if (s_playing_live == slot)
        return false;                 /* 播放器正在读这个槽：调用方要先 TV_Suspend() */

    s_live_writing[slot] = true;      /* 先占住槽，分配期间播放器也不会读它 */
    if (s_live_cap[slot] < bytes) {
        /* 先申请新的，成功后再释放旧的：申请失败时旧槽还能继续播 */
        uint8_t *p = (uint8_t *)heap_caps_aligned_alloc(16, bytes,
                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (p == NULL) {
            s_live_writing[slot] = false;
            ESP_LOGE(TAG, "推送槽 %c 申请 %u 字节 PSRAM 失败", slot ? 'B' : 'A', (unsigned)bytes);
            return false;
        }
        if (s_live_buf[slot] != NULL)
            heap_caps_free(s_live_buf[slot]);
        s_live_buf[slot] = p;
        s_live_cap[slot] = bytes;
    }

    s_live_wlen[slot]  = 0;
    s_live_len[slot]   = 0;          /* 写完 Commit 才变有效 */
    return true;
}

bool TV_LiveSlotBusy(int slot)
{
    if (slot < 0 || slot > 1)
        return false;
    return (s_playing_live == slot) || s_live_writing[slot];
}

bool TV_LiveSlotWrite(int slot, const uint8_t *data, int len)
{
    if (slot < 0 || slot > 1 || data == NULL || len <= 0)
        return false;
    if (!s_live_writing[slot] || s_live_buf[slot] == NULL)
        return false;
    if (s_live_wlen[slot] + (uint32_t)len > s_live_cap[slot])
        return false;

    memcpy(s_live_buf[slot] + s_live_wlen[slot], data, (size_t)len);
    s_live_wlen[slot] += (uint32_t)len;
    return true;
}

void TV_LiveSlotCommit(int slot)
{
    if (slot < 0 || slot > 1)
        return;
    s_live_len[slot]     = s_live_wlen[slot];
    s_live_writing[slot] = false;
}

void TV_LiveSlotAbort(int slot)
{
    if (slot < 0 || slot > 1)
        return;
    s_live_len[slot]     = 0;
    s_live_wlen[slot]    = 0;
    s_live_writing[slot] = false;
}

int TV_LiveState(void) { return s_live_slot; }
uint32_t TV_FramePos(void) { return s_frame_pos; }
uint32_t TV_FrameCount(void) { return s_frame_total; }

bool TV_GetAutoRotate(void)
{
    if (!s_cfg_loaded)
        tv_cfg_load();
    return s_auto_rotate;
}

void TV_SetAutoRotate(bool on)
{
    if (!s_cfg_loaded)
        tv_cfg_load();
    if (s_auto_rotate == on)
        return;
    s_auto_rotate = on;
    tv_cfg_save_bool("rotate", on);
    ESP_LOGI(TAG, "自动轮播 %s", on ? "开（一张接一张）" : "关（只播第一张）");
}

bool TV_GetFlip(void)
{
    if (!s_cfg_loaded)
        tv_cfg_load();
    return s_flip;
}

void TV_SetFlip(bool on)
{
    if (!s_cfg_loaded)
        tv_cfg_load();
    if (s_flip == on)
        return;
    s_flip = on;
    tv_cfg_save_bool("flip", on);
    ESP_LOGI(TAG, "画面倒转 %s", on ? "开（270°）" : "关（90°）");

    /* 正在小电视里就立刻翻过来，不用退出重进——但不能在这里转：
     * 本函数由网页（HTTP 任务）调用，旋转交给 LVGL 定时器落地，下一帧就生效。 */
    if (s_active)
        s_flip_req = on ? 1 : 0;
}

/* ---------------- 播放列表 ---------------- */

/* "tv03.bin" -> 3；不是这格式返回 -1 */
static int tv_name_index(const char *n)
{
    if (n[0] != 't' || n[1] != 'v')
        return -1;
    const char *p = n + 2;
    if (*p < '0' || *p > '9')
        return -1;
    int v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        if (v > 9999)
            return -1;
        p++;
    }
    return strcmp(p, ".bin") == 0 ? v : -1;
}

/* 扫 /spiffs，把 tv<数字>.bin 收进调用者给的数组并按数字排序；返回张数。
 * 之所以传数组进来：播放任务和 HTTP 任务会同时用到列表，共用一份全局数组会打架。 */
static int tv_scan_into(char (*dst)[20], int max)
{
    int n = 0;
    DIR *d = opendir(TV_MOUNT);
    if (d == NULL) {
        ESP_LOGW(TAG, "打不开 %s", TV_MOUNT);
        return 0;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < max) {
        if (tv_name_index(e->d_name) < 0)
            continue;
        if (strlen(e->d_name) >= 20)
            continue;
        strcpy(dst[n++], e->d_name);
    }
    closedir(d);

    /* 按文件名里的数字排（tv1 < tv02 < tv10，纯字典序会排错） */
    for (int i = 1; i < n; i++) {
        char tmp[20];
        strcpy(tmp, dst[i]);
        int j = i - 1;
        while (j >= 0 && tv_name_index(dst[j]) > tv_name_index(tmp)) {
            strcpy(dst[j + 1], dst[j]);
            j--;
        }
        strcpy(dst[j + 1], tmp);
    }
    return n;
}

static void tv_scan_playlist(void)
{
    s_list_n = tv_scan_into(s_list, TV_MAX_ITEMS);
    ESP_LOGI(TAG, "播放列表 %d 张", s_list_n);
}

int TV_ListItems(tv_item_t *out, int max)
{
    tv_fs_mount();

    char names[TV_MAX_ITEMS][20];
    int n = tv_scan_into(names, TV_MAX_ITEMS);

    int cnt = 0;
    for (int i = 0; i < n && cnt < max; i++) {
        char path[48];
        struct stat st;
        /* 用 %.19s 把名字长度显式约束在 19 字节（names 每行就是 char[20]）：
         * 拼出来最长 7+1+19=27 < 48，GCC 在 -O2 下才算得出"装得下"。
         * 原来写 %s，GCC 按整个二维数组末尾估长度（479 字节），
         * 在 -Werror=all 下直接判成 format-truncation 错误。 */
        snprintf(path, sizeof(path), "%s/%.19s", TV_MOUNT, names[i]);
        if (stat(path, &st) != 0)
            continue;
        strncpy(out[cnt].name, names[i], sizeof(out[cnt].name) - 1);
        out[cnt].name[sizeof(out[cnt].name) - 1] = '\0';
        out[cnt].size = (uint32_t)st.st_size;
        cnt++;
    }
    return cnt;
}

int TV_DeleteAllItems(void)
{
    tv_fs_mount();

    char names[TV_MAX_ITEMS][20];
    int n = tv_scan_into(names, TV_MAX_ITEMS);

    int cnt = 0;
    for (int i = 0; i < n; i++) {
        char path[48];
        /* 用 %.19s 把名字长度显式约束在 19 字节（names 每行就是 char[20]）：
         * 拼出来最长 7+1+19=27 < 48，GCC 在 -O2 下才算得出"装得下"。
         * 原来写 %s，GCC 按整个二维数组末尾估长度（479 字节），
         * 在 -Werror=all 下直接判成 format-truncation 错误。 */
        snprintf(path, sizeof(path), "%s/%.19s", TV_MOUNT, names[i]);
        if (remove(path) == 0)
            cnt++;
    }

    /* 推送模式的 A/B 槽也一起清掉，不然白占 1MB 左右的空间 */
    if (s_live_slot < 0) {
        if (remove(TV_MOUNT "/" TV_LIVE_A) == 0)
            cnt++;
        if (remove(TV_MOUNT "/" TV_LIVE_B) == 0)
            cnt++;
    }
    return cnt;
}

/* ---------------- JPEG 解码 ---------------- */

static bool tv_decode_jpeg(const uint8_t *jpeg, int jpeg_len, uint8_t *out)
{
    jpeg_dec_config_t cfg = {
        .output_type  = JPEG_PIXEL_FORMAT_RGB565_LE,
        .scale        = { .width = 0, .height = 0 },
        .clipper      = { .width = 0, .height = 0 },
        .rotate       = JPEG_ROTATE_0D,
        .block_enable = false,
    };

    jpeg_dec_handle_t dec = NULL;
    if (jpeg_dec_open(&cfg, &dec) != JPEG_ERR_OK || dec == NULL) {
        ESP_LOGE(TAG, "jpeg_dec_open 失败");
        return false;
    }

    jpeg_dec_io_t io;
    memset(&io, 0, sizeof(io));
    jpeg_dec_header_info_t info;
    memset(&info, 0, sizeof(info));
    io.inbuf     = (uint8_t *)jpeg;
    io.inbuf_len = jpeg_len;

    bool ok = false;
    if (jpeg_dec_parse_header(dec, &io, &info) != JPEG_ERR_OK) {
        ESP_LOGE(TAG, "JPEG 头解析失败");
        goto done;
    }
    if (info.width != SCR_W || info.height != SCR_H) {
        ESP_LOGE(TAG, "壁纸是 %ux%u，不是 %dx%d（用 --rotate 重新转一份）",
                 info.width, info.height, SCR_W, SCR_H);
        goto done;
    }

    io.outbuf = out;
    if (jpeg_dec_process(dec, &io) != JPEG_ERR_OK || io.out_size != RGB_BUF_BYTES) {
        ESP_LOGE(TAG, "jpeg_dec_process 失败（out=%d）", io.out_size);
        goto done;
    }
    ok = true;

done:
    jpeg_dec_close(dec);
    return ok;
}

/* ---------------- 读帧 + 解码（后台任务） ---------------- */

/* 同一个文件连续失败只打一条日志：推送模式下手机每 9 秒覆盖一次槽，
 * 打开失败会 3 次/秒地重试，不打折会刷爆串口。 */
static char s_open_fail[20];

static void tv_open_warn(const char *name, const char *why)
{
    if (strcmp(s_open_fail, name) == 0)
        return;
    strncpy(s_open_fail, name, sizeof(s_open_fail) - 1);
    s_open_fail[sizeof(s_open_fail) - 1] = '\0';
    ESP_LOGW(TAG, "%s %s", name, why);
}

/* 打开一张壁纸并校验头；成功返回文件句柄，失败返回 NULL */
static FILE *tv_open_item(const char *name)
{
    char path[48];
    snprintf(path, sizeof(path), "%s/%s", TV_MOUNT, name);

    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        tv_open_warn(name, "打不开（还没写好？）");
        return NULL;
    }

    tv_hdr_t h;
    if (fread(&h, 1, sizeof(h), f) != sizeof(h) ||
        memcmp(h.magic, "MJP1", 4) != 0 ||
        h.width != SCR_W || h.height != SCR_H ||
        h.frameCount == 0 || h.frameCount > 4096) {
        char why[48];
        snprintf(why, sizeof(why), "头不对（要 %dx%d），跳过", SCR_W, SCR_H);
        tv_open_warn(name, why);
        fclose(f);
        return NULL;
    }
    s_open_fail[0] = '\0';      /* 成功就重置，下次坏文件还能报一次 */

    s_hdr = h;
    s_frame_interval_ms = h.fpsTimes100 ? (100000u / h.fpsTimes100) : 100u;
    if (s_frame_interval_ms == 0)
        s_frame_interval_ms = 1;

    ESP_LOGI(TAG, "播放 %s：%u 帧 @ %u fps", name,
             (unsigned)h.frameCount, (unsigned)(h.fpsTimes100 / 100));
    return f;
}

static void tv_pipeline_task(void *arg)
{
    (void)arg;

    tv_fs_mount();
    tv_scan_playlist();

    if (s_list_n == 0 && s_live_slot < 0) {
        ESP_LOGW(TAG, "storage 里没有 tv*.bin，只显示时间");
        s_media_ok = false;
        s_task_run = false;
        s_task_h   = NULL;
        vTaskDelete(NULL);
        return;
    }

    s_media_ok      = true;
    s_ready_slot    = -1;
    s_frame_pending = false;
    s_last_frame_ms = lv_tick_get();

    int   idx      = 0;   /* 当前播列表里第几张 */
    int   bad      = 0;   /* 连续打不开的张数 */
    int   bad_same = 0;   /* 同一张连续解码失败次数 */
    int   slot     = 0;
    FILE *f        = NULL;

    while (!s_stop_req) {
        /* 每轮先看模式：-1 走播放列表，0/1 播 PSRAM 里手机推来的槽 */
        int live = s_live_slot;

        /* ---------- 手机推送：整段从 PSRAM 读，不碰 Flash ---------- */
        if (live >= 0) {
            const uint8_t *buf    = s_live_buf[live];
            uint32_t       buflen = s_live_len[live];

            if (s_live_writing[live] || buf == NULL || buflen < sizeof(tv_hdr_t)) {
                /* 手机还没推第一张 / 正在写：安静等，别让守护误判成卡住 */
                s_last_frame_ms = lv_tick_get();
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }

            /* 先占住这个槽，HTTP 任务看到 busy 就不会释放/重分配 */
            s_playing_live = live;

            tv_hdr_t h;
            memcpy(&h, buf, sizeof(h));
            if (memcmp(h.magic, "MJP1", 4) != 0 || h.width != SCR_W || h.height != SCR_H ||
                h.frameCount == 0 || h.frameCount > 4096 ||
                h.headerSize < sizeof(h) || h.headerSize > buflen) {
                tv_open_warn(live == 0 ? TV_LIVE_A : TV_LIVE_B, "头不对（等新一段）");
                s_playing_live = -1;
                s_last_frame_ms = lv_tick_get();
                vTaskDelay(pdMS_TO_TICKS(200));
                continue;
            }

            s_hdr = h;
            s_frame_interval_ms = h.fpsTimes100 ? (100000u / h.fpsTimes100) : 100u;
            if (s_frame_interval_ms == 0)
                s_frame_interval_ms = 1;
            s_frame_pos     = 0;
            s_frame_total   = h.frameCount;
            s_ready_slot    = -1;
            s_frame_pending = false;

            uint32_t off = h.headerSize;
            for (uint32_t i = 0; i < h.frameCount && !s_stop_req; i++) {
                /* 这里**不要**因为 s_live_slot 变了就提前 break：
                 * 手机是在新一段开始时推下一张的，当前这段必须完整播完，
                 * 播完回到外层循环才切到新槽（切换无撕裂）。 */
                if (buflen - off < 4) {
                    ESP_LOGW(TAG, "推送槽帧头越界 %u", (unsigned)i);
                    break;
                }
                uint32_t len = 0;
                memcpy(&len, buf + off, 4);
                off += 4;
                if (len == 0 || len > JPEG_BUF_BYTES || buflen - off < len) {
                    ESP_LOGW(TAG, "推送槽帧长度异常 %u", (unsigned)i);
                    break;
                }
                /* 拷到 16 字节对齐的解码输入缓冲，和文件播放路径保持一致 */
                memcpy(s_jpeg_buf[slot], buf + off, len);
                if (!tv_decode_jpeg(s_jpeg_buf[slot], (int)len, s_rgb_buf[slot])) {
                    ESP_LOGW(TAG, "推送槽帧 %u 解码失败", (unsigned)i);
                    break;
                }
                off += len;

                s_ready_slot    = slot;
                s_frame_pending = true;
                s_frame_pos     = i;
                s_last_frame_ms = lv_tick_get();

                TickType_t wait = pdMS_TO_TICKS(s_frame_interval_ms * 2);
                while (s_frame_pending && wait > 0 && !s_stop_req) {
                    vTaskDelay(pdMS_TO_TICKS(5));
                    wait -= pdMS_TO_TICKS(5);
                }
                slot ^= 1;
            }

            s_playing_live  = -1;
            s_ready_slot    = -1;
            s_frame_pending = false;
            vTaskDelay(pdMS_TO_TICKS(60));
            continue;
        }

        /* ---------- 播放列表（storage 里的文件） ---------- */
        if (s_list_n <= 0) {
            ESP_LOGE(TAG, "列表里没有能播的壁纸");
            s_media_ok = false;
            break;
        }
        const char *cur = s_list[idx];

        if (f == NULL) {
            f = tv_open_item(cur);
            if (f == NULL) {
                if (++bad >= s_list_n) {
                    ESP_LOGE(TAG, "列表里没有能播的壁纸");
                    s_media_ok = false;
                    break;
                }
                idx = (idx + 1) % s_list_n;
                continue;
            }
            bad = 0;
            s_frame_pos     = 0;
            s_frame_total   = s_hdr.frameCount;
            s_ready_slot    = -1;
            s_frame_pending = false;
        }

        fseek(f, (long)s_hdr.headerSize, SEEK_SET);

        bool aborted = false;
        for (uint32_t i = 0; i < s_hdr.frameCount && !s_stop_req; i++) {
            uint32_t len = 0;
            if (fread(&len, 1, 4, f) != 4 || len == 0 || len > JPEG_BUF_BYTES) {
                ESP_LOGW(TAG, "%s 帧 %u 长度异常", cur, (unsigned)i);
                aborted = true;
                break;
            }
            if (fread(s_jpeg_buf[slot], 1, len, f) != len) {
                ESP_LOGW(TAG, "%s 帧 %u 读不完整", cur, (unsigned)i);
                aborted = true;
                break;
            }
            if (!tv_decode_jpeg(s_jpeg_buf[slot], (int)len, s_rgb_buf[slot])) {
                ESP_LOGW(TAG, "%s 帧 %u 解码失败", cur, (unsigned)i);
                aborted = true;
                break;
            }

            s_ready_slot    = slot;
            s_frame_pending = true;
            s_frame_pos     = i;
            s_last_frame_ms = lv_tick_get();   /* 守护用：还在出帧就说明没卡 */

            TickType_t wait = pdMS_TO_TICKS(s_frame_interval_ms * 2);
            while (s_frame_pending && wait > 0 && !s_stop_req) {
                vTaskDelay(pdMS_TO_TICKS(5));
                wait -= pdMS_TO_TICKS(5);
            }
            slot ^= 1;
        }

        fclose(f);
        f = NULL;
        if (s_stop_req)
            break;

        s_ready_slot    = -1;
        s_frame_pending = false;

        /* 播放列表模式：换不换下一张由「自动轮播」决定 */
        if (aborted) {
            if (++bad_same >= 3) {
                bad_same = 0;
                if (s_list_n > 1)
                    idx = (idx + 1) % s_list_n;
            }
            vTaskDelay(pdMS_TO_TICKS(300));
        } else {
            bad_same = 0;
            if (s_auto_rotate && s_list_n > 1)
                idx = (idx + 1) % s_list_n;
            vTaskDelay(pdMS_TO_TICKS(120));
        }
    }

    if (f != NULL)
        fclose(f);

    s_task_run = false;
    s_task_h   = NULL;
    ESP_LOGI(TAG, "读帧任务退出");
    vTaskDelete(NULL);
}

/* ---------------- 守护：任务挂了/卡住就自动重启 ---------------- */

#define TV_STALL_MS     4000    /* 4 秒没出新帧就算卡住 */
#define TV_RESTART_MAX  5

static bool tv_start_task(void)
{
    s_playing_live = -1;
    s_task_run = true;
    if (xTaskCreate(tv_pipeline_task, "tv_pipe", 8192, NULL, 4, &s_task_h) != pdPASS) {
        s_task_run = false;
        s_task_h   = NULL;
        /* 诊断：任务栈从内部 RAM 分配，失败通常是内部堆碎片化。打印剩余量便于定位 */
        ESP_LOGE(TAG, "读帧任务创建失败（内部 RAM 剩余 %u / 历史最小 %u / 最大连续块 %u）",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        return false;
    }
    return true;
}

/* 每秒一次（LVGL 定时器 → 和 TV_Play/TV_Stop 同一个任务，不用加锁）
 * 两种情况会重启：任务意外退出、或者 4 秒没出新帧（卡在 fread/解码里）。
 * 注意这里只「喊停」不等待，避免把界面卡住；真正的重启在下一轮 tick 里做。 */
static void tv_guard_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_active || s_stop_req)
        return;                        /* 暂停 / 退出中，别插手 */

    uint32_t now = lv_tick_get();

    /* 上一轮已经喊停了，等任务自己收尾 */
    if (s_restart_ms != 0) {
        if (!s_task_run) {
            s_restart_ms = 0;
            s_stop_req   = false;
            if (s_restart_cnt < TV_RESTART_MAX) {
                s_restart_cnt++;
                if (tv_start_task())
                    ESP_LOGW(TAG, "播放器已重启（第 %d 次）", s_restart_cnt);
            } else {
                ESP_LOGE(TAG, "连续重启 %d 次都没起来，放弃（只留时间）", TV_RESTART_MAX);
                s_guard_giveup = true;
            }
        } else if (now - s_restart_ms > 8000) {
            /* 喊停 8 秒还不退：强杀重来。宁可丢一个文件句柄，也不能让屏冻着 */
            ESP_LOGE(TAG, "读帧任务 8 秒不响应，强制重启");
            if (s_task_h != NULL) {
                vTaskDelete(s_task_h);
                s_task_h = NULL;
            }
            s_task_run   = false;
            s_playing_live = -1;      /* 强杀时任务来不及清，这里补上 */
            s_stop_req   = false;
            s_restart_ms = 0;
            if (s_restart_cnt < TV_RESTART_MAX) {
                s_restart_cnt++;
                tv_start_task();
            }
        }
        return;
    }

    if (!s_media_ok || s_guard_giveup)
        return;                        /* 没壁纸可播 / 已经放弃，重启也没用 */

    bool dead  = !s_task_run;
    bool stuck = s_task_run && (now - s_last_frame_ms > TV_STALL_MS);

    if (dead || stuck) {
        ESP_LOGW(TAG, "播放器%s，准备重启", dead ? "已退出" : "卡住");
        s_stop_req    = true;
        s_restart_ms  = now ? now : 1;
        s_restart_cnt = 0;
    }
}

/* ---------------- 界面 ---------------- */

/* 上一次写入时钟标签的文本。必须随每次进入小电视清空：
 * 不清的话“退出后同一分钟再进来”会因为文本没变而跳过刷新，
 * 新建的标签就停在 LVGL 默认的 "Text" 上。 */
static char s_clock_last[16];

static void tv_clock_update(void)
{
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);

    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d", tm_now.tm_hour, tm_now.tm_min);

    /* 标签刚建好时（文本是空串）一定要写，别让默认的 "Text" 留在屏上；
     * 之后才按内容去重，避免每分钟重复 set_text 触发多余重绘。 */
    if (s_time != NULL && lv_obj_is_valid(s_time)) {
        const char *cur = lv_label_get_text(s_time);
        if (cur == NULL || strcmp(cur, buf) != 0) {
            lv_label_set_text(s_time, buf);
            if (s_time_sh != NULL && lv_obj_is_valid(s_time_sh))
                lv_label_set_text(s_time_sh, buf);
        }
    }

    strcpy(s_clock_last, buf);
}

static void tv_clock_timer_cb(lv_timer_t *t)
{
    (void)t;
    tv_clock_update();
}

static void tv_tick_cb(lv_timer_t *t)
{
    (void)t;

    /* 网页切了「倒转画面」：在这里落地（本回调跑在 LVGL 任务里）。
     * 放在最前面，没新帧的时候也要能翻。 */
    int req = s_flip_req;
    if (req >= 0) {
        s_flip_req = -1;
        tv_apply_rotation(req != 0);
    }

    if (!s_frame_pending)
        return;

    int slot = s_ready_slot;
    if (slot < 0 || slot > 1 || s_rgb_buf[slot] == NULL)
        return;

    s_dsc.data = s_rgb_buf[slot];
    lv_image_set_src(s_img, &s_dsc);
    lv_obj_invalidate(s_img);

    s_frame_pending = false;
}

static void tv_overlay_remove(void)
{
    if (s_root != NULL && lv_obj_is_valid(s_root))
        lv_obj_del(s_root);
    s_root = NULL;
    s_img = NULL;
    s_time = NULL;
    s_time_sh = NULL;
}

/* 真正切横屏方向：只能在 LVGL 任务里调（tv_tick_cb / TV_Play / TV_Stop 都满足）。
 * 90° 和 270° 的逻辑分辨率都是 280×240，摆件层不用重建，换完让整屏重画一次即可。 */
static void tv_apply_rotation(bool flip)
{
    lv_display_t *disp = lv_display_get_default();
    lv_display_rotation_t rot = flip ? LV_DISPLAY_ROTATION_270 : LV_DISPLAY_ROTATION_90;

    if (lv_display_get_rotation(disp) == rot)
        return;

    lv_display_set_rotation(disp, rot);

    /* set_rotation 只改逻辑分辨率，不会自动作废已有像素：不整屏 invalidate
     * 的话，屏上会留着上一个方向的旧画面（退出小电视时同理）。 */
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
}

/* 时间标签：白字 + 一层淡黑影（不做 transform，避免申请 layer 缓冲） */
static lv_obj_t *tv_make_clock_label(lv_obj_t *parent, lv_color_t color, lv_opa_t opa,
                                     lv_coord_t dx, lv_coord_t dy)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, "");          /* 清掉 LVGL 新建 label 的默认文字 "Text" */
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_32, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(lbl, color, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(lbl, opa, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(lbl, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(lbl, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(lbl, LV_ALIGN_CENTER, dx, dy);
    return lbl;
}

static void tv_build_overlay(void)
{
    s_root = lv_obj_create(lv_layer_top());
    lv_obj_set_pos(s_root, 0, 0);
    lv_obj_set_size(s_root, SCR_W, SCR_H);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(s_root, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(s_root, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(s_root, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);   /* 保留 CLICKABLE：吞掉点击 */
    lv_obj_move_foreground(s_root);

    memset(&s_dsc, 0, sizeof(s_dsc));
    s_dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
    s_dsc.header.cf     = LV_COLOR_FORMAT_RGB565;
    s_dsc.header.w      = SCR_W;
    s_dsc.header.h      = SCR_H;
    s_dsc.header.stride = SCR_W * 2;
    s_dsc.data_size     = RGB_BUF_BYTES;
    s_dsc.data          = s_rgb_buf[0];

    s_img = lv_image_create(s_root);
    lv_obj_set_pos(s_img, 0, 0);
    lv_obj_set_size(s_img, SCR_W, SCR_H);
    lv_image_set_src(s_img, &s_dsc);
    lv_obj_remove_flag(s_img, LV_OBJ_FLAG_CLICKABLE);

    /* 时间：屏幕正中（横屏坐标），和首页同一个 montserrat_32 */
    s_time_sh = tv_make_clock_label(s_root, lv_color_black(), LV_OPA_40, 2, 2);
    s_time    = tv_make_clock_label(s_root, lv_color_white(), LV_OPA_COVER, 0, 0);

    s_clock_last[0] = '\0';      /* 新一轮必须真正写一次，别复用上次会话的缓存 */
    tv_clock_update();
}

/* ---------------- 对外接口 ---------------- */

bool TV_Active(void)
{
    return s_active;
}

/* 暂停播放：停掉读帧任务（文件句柄随之关闭），画面停在最后一帧。
 * 导入新壁纸前调用，避免边写边读。返回 true 表示任务已停干净。 */
bool TV_Suspend(void)
{
    if (!s_active)
        return true;

    s_restart_ms = 0;                      /* 主动暂停，守护别插手 */
    s_stop_req   = true;                   /* 任务在下一帧检查点退出 */
    for (int i = 0; i < 300 && s_task_run; i++)   /* 最多等 3 秒 */
        vTaskDelay(pdMS_TO_TICKS(10));

    if (s_task_run) {
        ESP_LOGE(TAG, "读帧任务没能停下");
        return false;
    }
    s_playing_live = -1;
    return true;
}

/* 继续播放：重新起读帧任务，会从新文件的第 0 帧开始 */
void TV_Resume(void)
{
    if (!s_active || s_task_run)
        return;

    s_stop_req      = false;
    s_restart_ms    = 0;
    s_ready_slot    = -1;
    s_frame_pending = false;

    tv_start_task();
}

void TV_Play(void)
{
    if (s_active)
        return;

    /* 上一次的读帧任务可能还在收尾（刚退出又进来），等它彻底走完再开新的，
     * 否则两个任务会同时写同一组缓冲。 */
    for (int i = 0; i < 100 && s_task_run; i++)
        vTaskDelay(pdMS_TO_TICKS(10));
    if (s_task_run) {
        ESP_LOGE(TAG, "上一个读帧任务还没退出，先不开新的");
        return;
    }

    for (int i = 0; i < 2; i++) {
        if (s_jpeg_buf[i] == NULL)
            s_jpeg_buf[i] = (uint8_t *)heap_caps_aligned_alloc(16, JPEG_BUF_BYTES,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_rgb_buf[i] == NULL)
            s_rgb_buf[i] = (uint8_t *)heap_caps_aligned_alloc(16, RGB_BUF_BYTES,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_jpeg_buf[i] == NULL || s_rgb_buf[i] == NULL) {
            ESP_LOGE(TAG, "PSRAM 不足，小电视打不开");
            return;
        }
        memset(s_rgb_buf[i], 0, RGB_BUF_BYTES);
    }

    s_active        = true;
    s_stop_req      = false;
    s_ready_slot    = -1;
    s_frame_pending = false;

    tv_cfg_load();                 /* 读「自动轮播 / 倒转画面」开关（默认都关） */
    s_restart_ms   = 0;
    s_restart_cnt  = 0;
    s_media_ok     = true;
    s_guard_giveup = false;

    s_flip_req = -1;
    tv_apply_rotation(s_flip);
    tv_build_overlay();

    s_timer = lv_timer_create(tv_tick_cb, 20, NULL);
    s_clock = lv_timer_create(tv_clock_timer_cb, 500, NULL);
    s_guard = lv_timer_create(tv_guard_cb, 1000, NULL);

    if (!tv_start_task()) {
        /* 读帧任务创建失败（内存不够）：不能只把 s_active 置 false 就完事，
         * 否则 overlay/定时器还留着，界面黑屏 + 时钟在跑，但 TV_Active() 已经是
         * false，长按退出会被拦 → 看起来就是「进得去、退不出、黑屏」。
         * 这里完整回滚：删定时器、删 overlay、切回竖屏，回到没进入的状态。 */
        ESP_LOGE(TAG, "小电视读帧任务起不来（内存不足），完整回滚");
        s_active = false;
        s_stop_req = true;
        if (s_timer != NULL) { lv_timer_delete(s_timer); s_timer = NULL; }
        if (s_clock != NULL) { lv_timer_delete(s_clock); s_clock = NULL; }
        if (s_guard != NULL) { lv_timer_delete(s_guard); s_guard = NULL; }
        tv_overlay_remove();
        lv_display_set_rotation(lv_display_get_default(), LV_DISPLAY_ROTATION_0);
        lv_obj_invalidate(lv_screen_active());
        lv_obj_invalidate(lv_layer_top());
        lv_refr_now(NULL);
        return;
    }
    ESP_LOGI(TAG, "进入小电视（自动轮播 %s）", s_auto_rotate ? "开" : "关");
}

void TV_Stop(void)
{
    if (!s_active)
        return;
    s_active   = false;
    s_stop_req = true;
    s_flip_req = -1;               /* 退出时丢掉还没落地的方向请求 */

    if (s_timer != NULL) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    if (s_clock != NULL) {
        lv_timer_delete(s_clock);
        s_clock = NULL;
    }
    if (s_guard != NULL) {
        lv_timer_delete(s_guard);
        s_guard = NULL;
    }
    tv_overlay_remove();

    /* 切回竖屏 + 立刻重画一次：只 invalidate 要等下一轮 lv_timer_handler，
     * 万一那一下没跑到，屏上就会一直停着最后一帧视频。 */
    lv_display_set_rotation(lv_display_get_default(), LV_DISPLAY_ROTATION_0);
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    lv_refr_now(NULL);

    s_ready_slot    = -1;
    s_frame_pending = false;

    ESP_LOGI(TAG, "退出小电视");
}
