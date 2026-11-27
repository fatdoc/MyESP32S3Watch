#pragma once

#include <stdbool.h>
#include <stdint.h>

/* 无源蜂鸣器音乐播放：
 *   - 两首：0=起风了，1=晴天
 *   - 播放任务独立运行，UI 不阻塞
 *   - 阈值报警优先：报警时会先 Music_Stop()，再短鸣两声 */

#define MUSIC_SONG_QIFENGLE  0
#define MUSIC_SONG_QINGTIAN  1
#define MUSIC_SONG_COUNT     2

void        Music_Init(void);          /* 创建播放任务（可重复调用） */
const char *Music_SongName(int idx);   /* 歌曲名，越界返回 "" */
bool        Music_Select(int idx);     /* 选择歌曲（播放中会拒绝） */
bool        Music_Play(void);          /* 播放/继续播放已选歌曲 */
void        Music_Pause(void);         /* 暂停当前播放，保留进度 */
void        Music_Stop(void);          /* 停止并归零进度（切页/报警用） */
bool        Music_IsPlaying(void);     /* 正在出声 */
bool        Music_IsPaused(void);      /* 已暂停，保留进度 */
bool        Music_IsFinished(void);    /* 当前歌曲已播完 */
int         Music_CurrentSong(void);   /* 当前选中的歌曲，-1=未选 */
