/*
* Copyright 2026 NXP
* NXP Proprietary. This software is owned or controlled by NXP and may only be used strictly in
* accordance with the applicable license terms. By expressly accepting such terms or by downloading, installing,
* activating and/or otherwise using the software, you are agreeing that you have read, and that you agree to
* comply with and are bound by, such license terms.  If you do not agree to be bound by the applicable license
* terms, then you may not retain, install, activate or otherwise use the software.
*/

#include "lvgl.h"
#include "gui_guider.h"
#include "widgets_init.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>


__attribute__((unused)) void kb_event_cb (lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *kb = lv_event_get_target(e);
    if(code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    }
}

__attribute__((unused)) void ta_event_cb (lv_event_t *e) {
#if LV_USE_KEYBOARD
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * ta = lv_event_get_target(e);
    lv_obj_t * kb = lv_event_get_user_data(e);

    if(code == LV_EVENT_FOCUSED) {
        if(lv_indev_get_type(lv_indev_active()) != LV_INDEV_TYPE_KEYPAD) {
            lv_keyboard_set_textarea(kb, ta);
            lv_obj_remove_flag(kb, LV_OBJ_FLAG_HIDDEN);
        }
    } else if(code == LV_EVENT_READY) {
        lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_state(ta, LV_STATE_FOCUSED);
        lv_indev_reset(NULL, ta);
    } else if(code == LV_EVENT_DEFOCUSED) {
        lv_keyboard_set_textarea(kb, NULL);
        lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    }
#endif
}

void clock_count(int *hour, int *min, int *sec)
{
    (*sec)++;
    if(*sec == 60)
    {
        *sec = 0;
        (*min)++;
    }
    if(*min == 60)
    {
        *min = 0;
        if(*hour < 12)
        {
            (*hour)++;
        } else {
            (*hour)++;
            *hour = *hour %12;
        }
    }
}

void digital_clock_count(int * hour, int * minute, int * seconds, char * meridiem)
{

    (*seconds)++;
    if(*seconds == 60) {
        *seconds = 0;
        (*minute)++;
    }
    if(*minute == 60) {
        *minute = 0;
        if(*hour < 12) {
            (*hour)++;
        }
        else {
            (*hour)++;
            (*hour) = (*hour) % 12;
        }
    }
    if(*hour == 12 && *seconds == 0 && *minute == 0) {
        if((lv_strcmp(meridiem, "PM") == 0)) {
            lv_strcpy(meridiem, "AM");
        }
        else {
            lv_strcpy(meridiem, "PM");
        }
    }
}


extern int Home_digital_clock_1_hour_value;
extern int Home_digital_clock_1_min_value;
extern int Home_digital_clock_1_sec_value;

/* 真机补丁：首页时钟改为读系统时间（开机由外部 RTC 校准，联网后由 SNTP 校准），
 * 原生成代码是自己累加计数，和真实时间无关。
 * 注意：LVGL 定时器从开机开始周期并不对齐整秒，若固定 1s 回调，
 * 显示翻转会永远晚 0~1 秒。这里每次回调按“离下一个整秒还有多久”重设周期，
 * 让秒钟正好在真实秒边界翻。 */
void Home_digital_clock_1_timer(lv_timer_t *timer)
{
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    if (lv_obj_is_valid(guider_ui.Home_digital_clock_1))
    {
        lv_label_set_text_fmt(guider_ui.Home_digital_clock_1, "%02d:%02d:%02d",
                              tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    }

    if (timer != NULL)
    {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        int ms_to_next_sec = 1000 - (int)(tv.tv_usec / 1000);
        if (ms_to_next_sec <= 0)
            ms_to_next_sec = 1;
        lv_timer_set_period(timer, (uint32_t)ms_to_next_sec);
    }
}

const lv_image_dsc_t * sleep_animimg_1_imgs[1] = {
    &sleep_animimg_1sleep12,
};
extern int sleep_digital_clock_1_hour_value;
extern int sleep_digital_clock_1_min_value;
extern int sleep_digital_clock_1_sec_value;

/* sim 补丁：睡眠页的秒表由适配层控制，只有点“开始”后才计时 */
void sim_sleep_tick(void);
void sleep_digital_clock_1_timer(lv_timer_t *timer)
{
    (void)timer;
    sim_sleep_tick();
}

