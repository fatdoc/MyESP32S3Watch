#pragma once

#include <stdbool.h>
#include <stdint.h>

/* 小电视：桌面摆件模式（全屏动态壁纸 + 中间一行时间，横屏）
 *
 * 点电视图标 → 确认 → TV_Play()：
 *   后台任务扫 storage 里的 /spiffs/tv<数字>.bin，按数字顺序播放；
 *   **默认只播第一张并循环**，手机网页打开「自动轮播」后才一张播完换下一张；
 *   用 esp_new_jpeg 解成 RGB565 双缓冲，LVGL 定时器把最新一帧换成背景图，
 *   中间压一行 montserrat_32 的时间。
 *   **播放页没有任何提示文字/图标**（只有时间本身）。
 * 播放期间主程序（MQTT / 传感器 / 计步 / 页面定时器）照常运行。
 * 退出：长按物理按键1 → 弹「是否退出小电视」→ 点“是” → TV_Stop()。
 *
 * 如果 storage 里一张 tv*.bin 都没有，界面仍会起来（黑底 + 时钟），只是不动。
 *
 * 壁纸由 tool/build_all_wallpapers.py 生成到 wallpaper_all（72 张 280×240 MJP1），
 * 网页（index.html）再把它们 POST 到 /tv?slot=NN（批量烧录）或 /tv?live=0|1（推送槽）。
 *
 * 文件格式（MJP1 容器，与 ESP32-S3-LVGL-Clock 参考工程一致，小端）：
 *   0  "MJP1"          4 字节魔数
 *   4  u16 version     = 1
 *   6  u16 headerSize  = 32
 *   8  u16 width       = 280
 *   10 u16 height      = 240
 *   12 u16 fpsTimes100
 *   14 u16 pixelFormat = 1
 *   16 u32 frameCount
 *   20 u32 maxFrameBytes
 *   24 u32 payloadCrc32（固件不校验）
 *   28 u32 reserved    IDX1 索引表位置
 *   32 帧数据区：每帧 = u32 byteCount + JPEG 数据
 *   ... IDX1 索引表："IDX1" + u32 frameCount + u32 offset[frameCount]
 */

/* storage 里的一张壁纸（给网页列清单用） */
typedef struct {
    char     name[20];   /* "tv03.bin" */
    uint32_t size;       /* 字节 */
} tv_item_t;

bool TV_Active(void);        /* 在小电视里 */
void TV_Play(void);          /* 点“是”后调用：建摆件层 + 起后台读帧任务循环播放 */
void TV_Stop(void);          /* 退出：置停止标志 + 删摆件层 + 切回竖屏 */
bool TV_Suspend(void);       /* 暂停读帧（传壁纸时用），画面停在最后一帧 */
void TV_Resume(void);        /* 继续播放：重新扫描列表，从第一张的第 0 帧开始 */

int  TV_ListItems(tv_item_t *out, int max);   /* 扫 /spiffs 里的 tv*.bin，返回张数 */
int  TV_DeleteAllItems(void);                 /* 删掉全部 tv*.bin，返回删掉的张数 */

/* 自动轮播开关（默认关：只播第一张，循环它自己）。
 * 手机网页上打开才一张接一张换；值存 NVS 的 tvcfg/rotate，掉电保留。 */
bool TV_GetAutoRotate(void);
void TV_SetAutoRotate(bool on);

/* 画面倒转（默认关 = 90°横屏，右倒着看；开 = 270°，左倒着看）。
 * 手机网页 POST /tv?flip=1|0 控制（index.html 的「倒转画面」开关、手表自带页也有一个）；
 * 值存 NVS 的 tvcfg/flip，掉电保留；播放中切换下一帧就生效，不用退出重进。
 * 只影响小电视，退出自动恢复竖屏。 */
bool TV_GetFlip(void);
void TV_SetFlip(bool on);

/* 手机推送模式（不受 storage 容量限制）
 *
 *   TV_LiveMode(0/1)  切到推送槽 A / B；TV_LiveMode(-1) 退回播放列表
 *   播放器在「一段播完的边界」才换槽，所以手机上一般是：
 *     播 A 的时候往 B 写 → 写完 TV_LiveMode(1) → 播完 A 自动切 B → 再往 A 写…
 *   两个槽的数据直接放在 PSRAM（不写 storage/Flash，避免推送时界面卡顿），
 *   和播放列表的 tv<数字>.bin 互不干扰（推模式时播放列表不参与）。
 */
void     TV_LiveMode(int slot);     /* -1 退出，0=A，1=B */
int      TV_LiveState(void);        /* 当前模式：-1 / 0 / 1 */
uint32_t TV_FramePos(void);         /* 当前这一段播到第几帧（手机用来判断该换片了） */
uint32_t TV_FrameCount(void);       /* 当前这一段一共几帧 */

/* 手机推送的数据直接放 PSRAM（不再写 storage/Flash）。
 * 写盘会关 Flash cache，推送期间界面和视频会一卡一卡；放内存就不会。
 * 正常流程：Begin(另一槽) → 循环 Write → Commit → TV_LiveMode(槽)。
 * 如果正在写当前播放的槽，调用方要先 TV_Suspend() 再 Begin。 */
bool TV_LiveSlotBegin(int slot, uint32_t bytes);          /* 分配/复用槽缓冲，false=内存不够/正被读取 */
bool TV_LiveSlotBusy(int slot);                            /* 播放器正在读这个槽（写之前要先 Suspend） */
bool TV_LiveSlotWrite(int slot, const uint8_t *data, int len);
void TV_LiveSlotCommit(int slot);                          /* 标记这一段可用 */
void TV_LiveSlotAbort(int slot);                           /* 丢弃半截数据 */
