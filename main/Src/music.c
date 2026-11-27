/*
 * 无源蜂鸣器音乐：起风了 / 晴天
 *
 * 乐谱来自 蜂鸣器音乐Project（STM32 版）：
 *   {音符, 时长基数}：两首均 1 基数=100ms
 *   倍速：起风了 0.82x，晴天 1.0x
 *   P=休止符，L/M/H=低/中/高音，带 _ 的是升半音
 * 这里把音符编号映射成 Hz，用 LEDC PWM 驱动无源蜂鸣器。
 *
 * 播放放在独立任务里，UI 只负责选歌/开始/暂停；暂停标志每 20ms 检查一次。
 */

#include "Inc/music.h"
#include "Inc/buzzer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"

static const char *TAG = "music";

/* ======================== 音符编号 ======================== */

#define P   0
#define L1  1
#define L1_ 2
#define L2  3
#define L2_ 4
#define L3  5
#define L4  6
#define L4_ 7
#define L5  8
#define L5_ 9
#define L6  10
#define L6_ 11
#define L7  12
#define M1  13
#define M1_ 14
#define M2  15
#define M2_ 16
#define M3  17
#define M4  18
#define M4_ 19
#define M5  20
#define M5_ 21
#define M6  22
#define M6_ 23
#define M7  24
#define H1  25
#define H1_ 26
#define H2  27
#define H2_ 28
#define H3  29
#define H4  30
#define H4_ 31
#define H5  32
#define H5_ 33
#define H6  34
#define H6_ 35
#define H7  36

/* 音符编号 -> 频率（C 调，与 C调音符与频率对照表.txt 一致） */
static const uint16_t MUSIC_FREQ[37] = {
    0,      /* P 休止 */
    262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494,   /* L1..L7 */
    523, 554, 587, 622, 659, 698, 740, 784, 831, 880, 932, 988,   /* M1..M7 */
    1046, 1109, 1175, 1245, 1318, 1397, 1480, 1568, 1661, 1760, 1865, 1976 /* H1..H7 */
};

/* ======================== 乐谱 ======================== */

static const uint8_t MUSIC_QIFENGLE[][2] = {
    {P,4},
    {M4,2},{M4_,2},{M5_,2},{M6_,2},{L6_,4},{H1_,2},{M6_,6},{P,2},{M4,2},{M4_,2},{M5_,2},{M6_,2},{L5_,4},{H1_,2},{M6_,2},{M5_,2},{M6_,2},{M4_,2},{M5_,2},{M4,2},{M4_,2},
    {M1_,2},{P,4},{M4,2},{M4_,2},{M5_,2},{M6_,2},{L6_,4},{H1_,2},{M6_,6},{P,2},{M4,2},{M4_,2},{M5_,2},{M6_,2},{L5_,4},{H1_,2},{M6_,2},{M5_,2},{M6_,2},{M4_,2},{M5_,2},
    {M4,2},{M4_,2},{M1_,2},{P,4},{L5_,6},{L4_,2},{L5_,6},{L4_,2},{L5_,4},{L6_,4},{M1_,4},{L6_,4},{L5_,6},{L4_,2},{L5_,6},{L4_,2},{L5_,2},{L6_,2},{L5_,2},{L4_,2},{L1,4},{P,4},{L5_,6},
    {L4_,2},{L5_,6},{L4_,2},{L5_,4},{L6_,4},{M1_,4},{L6_,4},{L5_,6},{L6_,2},{L5_,4},{L4_,4},{L5_,8},{P,8},{L5_,6},{L4_,2},{L5_,6},{L4_,2},{L5_,4},{L6_,4},{M1_,4},{L6_,4},{L5_,6},{L6_,2},
    {L5_,4},{L4_,4},{L2,4},{P,4},{L6_,2},{L5_,2},{L4_,2},{L5_,2},{L4_,4},{P,4},{L6_,2},{L5_,2},{L4_,2},{L5_,2},{L4_,4},{P,4},{L6_,2},{L5_,2},{L4_,2},{L5_,2},{L4_,8},{P,8},{P,4},{L4_,4},
    {L5_,4},{L6_,4},{L4_,4},{M2_,4},{M1_,2},{M2_,6},{P,2},{L4_,2},{M4,4},{M2_,2},{M4,6},{P,4},{M4,4},{M2_,2},{M4,6},{L6_,4},{M4_,2},{M5_,2},{M4_,2},{M4,2},{M2_,4},{M1_,4},
    {M2_,4},{M1_,2},{M2_,4},{M1_,2},{M2_,2},{M1_,2},{M2_,4},{M1_,2},{L5_,4},{M1_,4},{L6_,8},{P,8},{L4_,4},{L5_,4},{L6_,4},{L4_,4},{M2_,4},{M1_,2},{M2_,6},{P,2},{L4_,2},{M4,4},
    {M2_,2},{M4,6},{P,4},{M4,4},{M2_,2},{M4,6},{L6_,4},{M4_,2},{M5_,2},{M4_,2},{M4,2},{M2_,4},{M1_,4},{M2_,4},{M6_,2},{M6_,6},{M1_,4},{M2_,4},{M6_,2},{M6_,4},{M1_,4},
    {M2_,2},{M2_,12},{P,4},{M4_,4},{M5_,4},{M6_,4},{H2_,2},{H1_,6},{H2_,2},{H1_,6},{H2_,2},{H1_,6},{M5_,4},{M6_,6},{H2_,2},{H1_,6},{H2_,2},{H1_,6},{H2_,2},{H1_,4},{M6_,8},
    {M5_,4},{M4_,2},{M2_,4},{M4_,4},{M4_,2},{M5_,4},{M4_,2},{M2_,4},{M4_,4},{M6_,8},{M6_,4},{M5_,6},{P,4},{M4_,4},{M5_,4},{M6_,4},{H2_,2},{H1_,6},{H2_,2},{H1_,6},{H2_,2},
    {H1_,6},{P,2},{M5_,2},{M6_,4},{H2_,2},{H1_,6},{H2_,2},{H1_,6},{H2_,2},{H1_,6},{M6_,6},{M5_,4},{M4_,2},{M2_,4},{M6_,4},{M5_,4},{M4_,2},{M2_,4},{M2_,2},{M4_,2},{M4_,8},
    {P,4},{M2_,2},{M6_,6},{M5_,4},{M4_,2},{M2_,4},{M6_,4},{M5_,4},{M4_,2},{M2_,4},{M2_,2},{M4_,6},{M4_,8},{0xFF,0xFF}
};

static const uint8_t MUSIC_QINGTIAN[][2] = {
    {L6_,4},{M1_,4},{M5_,4},{M1_,4},{L4_,4},{L5_,2},{L6_,2},{M5_,4},{M1_,4},{M1_,4},{L5_,4},
    {M5_,4},{M1_,4},{M1_,4},{M5_,4},{M1,4},{M5_,4},{L6_,4},{M1_,4},{M5_,4},{M1_,4},{L4_,4},
    {L5_,2},{L6_,2},{M5_,4},{M1_,4},{M1_,4},{L5_,4},{M5_,4},{M1_,4},{M1_,4},{M5_,4},{L5_,2},
    {M1_,2},{M5_,4},{P,4},{M5_,4},{M5_,4},{M1_,4},{M1_,7},{M2_,4},{M4,4},{P,4},{M5_,4},
    {M5_,4},{M1_,4},{M1_,4},{M2_,2},{M4,2},{M2_,2},{M1_,2},{L5_,4},{P,4},{M5_,4},{M5_,4},
    {M1_,4},{M1_,7},{M2_,4},{M4,4},{P,4},{M4,7},{M2_,2},{M4,2},{M4_,2},{M4,2},{M2_,2},
    {M4_,2},{M4,2},{M2_,2},{M1_,4},{L5_,4},{M1_,4},{M1_,4},{M4,4},{M4_,4},{M4,4},{M2_,4},
    {M1_,2},{M2_,2},{M4,4},{M4,4},{M4,4},{M4,4},{M2_,2},{M4,2},{M2_,4},{M1_,7},{L5_,4},
    {M1_,4},{M2_,4},{M4,4},{M4_,4},{M4,4},{M2_,4},{M1_,2},{M2_,2},{M4,4},{M4,4},{M4,4},
    {M4,4},{M2_,2},{M4,2},{M2_,4},{M1_,5},{P,29},{M1_,2},{M1_,2},{M1_,2},{M1_,2},{L6_,4},
    {M1,4},{M1_,4},{M5_,4},{M4_,4},{M4,4},{M1_,4},{M2,9},{P,4},{M1_,2},{M1_,2},{M1_,2},
    {M1_,2},{M4,4},{M1_,4},{L6_,4},{M1,4},{M1_,4},{M5_,4},{M4_,4},{M4,4},{M1_,4},{M2_,9},
    {M4,4},{M2_,4},{M4_,4},{M4,7},{M1_,4},{M5_,4},{H1,4},{H1_,4},{H1,4},{M5_,4},{M1_,4},
    {P,4},{M1_,4},{M6_,4},{M6_,4},{P,4},{M6_,4},{M5_,4},{M5_,4},{P,4},{M5_,4},{M4_,4},
    {M4,4},{M2_,4},{M4,4},{M4_,4},{M4,9},{P,5},{M4,4},{M4_,4},{M5_,4},{M4,4},{P,4},{M4_,4},
    {M5_,4},{H1,4},{H2_,4},{H1,4},{H1_,4},{H1_,9},{P,4},{H1_,4},{H1_,4},{M5_,4},{M5_,4},
    {M6_,4},{M5_,4},{M4_,4},{M2_,4},{M4,4},{M4_,4},{M5_,4},{M6_,4},{M1_,4},{M6_,5},{H1,2},
    {H1,7},{M4,4},{M2_,4},{M4_,4},{M4,4},{P,4},{M1_,4},{M5_,4},{H1,4},{H1_,4},{H1,4},
    {M5_,4},{M1_,4},{P,4},{M1_,4},{M6_,4},{M6_,4},{P,4},{M6_,4},{M5_,4},{M5_,4},{P,4},
    {M5_,4},{M4_,4},{M4,4},{M2_,4},{M4,4},{M4_,4},{M4,11},{P,4},{M4,4},{M4_,4},{M5_,4},
    {M4,4},{P,4},{M4_,4},{M5_,4},{H1,4},{H2_,4},{H1,4},{H1_,4},{H1_,9},{P,4},{M1_,4},
    {H1_,4},{M5_,4},{M5_,4},{M6_,4},{M5_,4},{M4_,4},{L6_,4},{M1,4},{M1_,4},{M2_,4},{M4,4},
    {M2_,7},{P,1},{M4,4},{M1_,14},
    {0xFF,0xFF}
};

static const uint8_t (*const MUSIC_SONGS[MUSIC_SONG_COUNT])[2] = {
    MUSIC_QIFENGLE,
    MUSIC_QINGTIAN,
};

static const char *const MUSIC_NAMES[MUSIC_SONG_COUNT] = {
    "起风了",
    "晴天",
};

/* ======================== 播放状态 ======================== */

/* 基础参数：时长基数 100ms、音符间 10ms。
 * 倍速按曲目配置：起风了 0.82 倍速，晴天 1.0 倍速。 */
#define MUSIC_UNIT_MS  100u
#define MUSIC_GAP_MS   10u
static const uint16_t MUSIC_SPEED_X100[MUSIC_SONG_COUNT] = { 82, 100 };

static volatile bool s_playing;     /* 任务正在出声 */
static volatile bool s_paused;      /* 已暂停，s_note_idx 保留 */
static volatile bool s_finished;    /* 当前歌曲播完 */
static volatile bool s_pause_req;   /* UI 请求暂停，任务收尾时落地 */
static volatile int  s_song = -1;   /* 当前选中歌曲 */
static volatile int  s_note_idx;    /* 当前/下次要播的音符下标 */
static volatile uint32_t s_seq;     /* 每次 Play/Stop/Select 递增，作废旧任务 */
static bool s_task_created;
static SemaphoreHandle_t s_lock;     /* 保护“播完”和“刚点下一首”的竞态 */

static bool music_wait_ms(uint32_t ms, uint32_t my_seq)
{
    while (ms > 0) {
        if (s_pause_req || s_seq != my_seq)
            return false;
        uint32_t step = ms > 20 ? 20 : ms;
        vTaskDelay(pdMS_TO_TICKS(step));
        ms -= step;
    }
    return !s_pause_req && (s_seq == my_seq);
}

static void music_task(void *arg)
{
    (void)arg;
    uint32_t last_seq = 0;

    while (1) {
        if (s_seq == last_seq || !s_playing) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        last_seq = s_seq;
        int song;
        int start;
        if (s_lock != NULL) xSemaphoreTake(s_lock, portMAX_DELAY);
        song  = s_song;
        start = s_note_idx;
        if (s_lock != NULL) xSemaphoreGive(s_lock);

        if (song < 0 || song >= MUSIC_SONG_COUNT) {
            if (s_lock != NULL) xSemaphoreTake(s_lock, portMAX_DELAY);
            if (s_seq == last_seq) s_playing = false;
            if (s_lock != NULL) xSemaphoreGive(s_lock);
            continue;
        }

        const uint8_t (*p)[2] = MUSIC_SONGS[song];
        uint32_t speed = MUSIC_SPEED_X100[song];          /* 75 = 0.75 倍速 */
        uint32_t gap   = (MUSIC_GAP_MS * 100u + speed / 2u) / speed;
        bool reached_end = false;

        ESP_LOGI(TAG, "开始播放：%s（第 %d 个音符）", MUSIC_NAMES[song], start);

        for (int i = start; i < 4096; i++) {
            if (s_pause_req || s_seq != last_seq)
                break;

            if (s_lock != NULL) xSemaphoreTake(s_lock, portMAX_DELAY);
            if (s_seq == last_seq)
                s_note_idx = i;
            if (s_lock != NULL) xSemaphoreGive(s_lock);

            uint8_t note = p[i][0];
            uint8_t beats = p[i][1];
            if (note == 0xFF || beats == 0xFF) {
                reached_end = true;
                break;
            }

            /* 时长按倍速放大：0.82 倍速 → 时长 = 原时长 / 0.82 */
            uint32_t ms = ((uint32_t)beats * MUSIC_UNIT_MS * 100u + speed / 2u) / speed;
            if (note == 0) {
                Buzzer_Silence();
                if (!music_wait_ms(ms, last_seq))
                    break;
            } else if (note <= 36) {
                Buzzer_SetTone(MUSIC_FREQ[note]);
                if (!music_wait_ms(ms, last_seq)) {
                    Buzzer_Silence();
                    break;
                }
                Buzzer_Silence();
                if (!music_wait_ms(gap, last_seq))
                    break;
            } else {
                reached_end = true;
                break;
            }

            if (s_pause_req || s_seq != last_seq)
                break;
        }

        Buzzer_Silence();

        bool same = false, paused = false;
        if (s_lock != NULL) xSemaphoreTake(s_lock, portMAX_DELAY);
        same = (s_seq == last_seq);
        if (same) {
            paused = s_pause_req;
            s_playing = false;
            if (paused) {
                s_paused = true;
                s_pause_req = false;      /* 保留 s_note_idx，下一按继续 */
            } else {
                s_paused = false;
                s_finished = true;
                if (reached_end) s_note_idx = 0;
            }
        }
        if (s_lock != NULL) xSemaphoreGive(s_lock);

        if (same) {
            if (paused)
                ESP_LOGI(TAG, "已暂停：%s（第 %d 个音符）", MUSIC_NAMES[song], s_note_idx);
            else
                ESP_LOGI(TAG, "播放结束：%s", MUSIC_NAMES[song]);
        }
    }
}

static bool music_ensure_task(void)
{
    if (s_task_created)
        return true;
    if (s_lock == NULL)
        s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        ESP_LOGE(TAG, "音乐互斥锁创建失败");
        return false;
    }
    if (xTaskCreate(music_task, "music", 4096, NULL, 2, NULL) == pdPASS) {
        s_task_created = true;
        return true;
    }
    ESP_LOGE(TAG, "音乐任务创建失败");
    return false;
}

void Music_Init(void)
{
    (void)music_ensure_task();
}

const char *Music_SongName(int idx)
{
    if (idx < 0 || idx >= MUSIC_SONG_COUNT)
        return "";
    return MUSIC_NAMES[idx];
}

bool Music_Select(int idx)
{
    if (idx < 0 || idx >= MUSIC_SONG_COUNT)
        return false;
    if (!music_ensure_task())
        return false;

    if (s_lock != NULL) xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_playing && !s_pause_req) {     /* 真在播放时禁止切歌 */
        if (s_lock != NULL) xSemaphoreGive(s_lock);
        return false;
    }
    if (idx == s_song) {                 /* 同一首：保留暂停进度 */
        if (s_finished) {                /* 播完了再点同一首 = 从头来 */
            s_note_idx = 0;
            s_finished = false;
        }
        if (s_lock != NULL) xSemaphoreGive(s_lock);
        return true;
    }

    s_seq++;                             /* 作废可能还在收尾的旧任务 */
    s_song = idx;
    s_note_idx = 0;
    s_playing = false;
    s_paused = false;
    s_pause_req = false;
    s_finished = false;
    if (s_lock != NULL) xSemaphoreGive(s_lock);
    return true;
}

bool Music_Play(void)
{
    if (!music_ensure_task())
        return false;

    if (s_lock != NULL) xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_song < 0) {
        if (s_lock != NULL) xSemaphoreGive(s_lock);
        return false;
    }
    if (s_playing && !s_pause_req) {     /* 已经在播 */
        if (s_lock != NULL) xSemaphoreGive(s_lock);
        return true;
    }
    if (s_finished) {                    /* 播完了：从头开始 */
        s_note_idx = 0;
        s_finished = false;
    }
    s_pause_req = false;
    s_paused = false;
    s_playing = true;
    s_seq++;
    if (s_lock != NULL) xSemaphoreGive(s_lock);
    return true;
}

void Music_Pause(void)
{
    if (s_lock != NULL) xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_playing && !s_pause_req)
        s_pause_req = true;
    if (s_lock != NULL) xSemaphoreGive(s_lock);
}

void Music_Stop(void)
{
    if (s_lock != NULL) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_seq++;
    s_playing = false;
    s_pause_req = false;
    s_paused = false;
    s_finished = false;
    s_note_idx = 0;
    if (s_lock != NULL) xSemaphoreGive(s_lock);
}

bool Music_IsPlaying(void) { return s_playing && !s_pause_req; }
bool Music_IsPaused(void)  { return s_paused || s_pause_req; }
bool Music_IsFinished(void){ return s_finished; }
int  Music_CurrentSong(void) { return s_song; }
