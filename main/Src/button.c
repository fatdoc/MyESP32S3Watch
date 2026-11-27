/*
*********************************************************************************************************
*	文 件 名: button.c
*	功能说明: 物理按键驱动，GPIO输入模式 + 软件消抖
*	硬件连接: 确认键 -> GPIO1，返回键 -> GPIO2
*	极性: BTN_ACTIVE_LOW=1 时按下为低；=0 时按下为高，请按实际接线修改 button.h
*********************************************************************************************************
*/
#include "Inc/button.h"         /* 引脚宏、ButtonEvent 枚举 */
#include "driver/gpio.h"        /* gpio_config、gpio_get_level */
#include "esp_timer.h"          /* esp_timer_get_time：算长按时长 */
#include "freertos/FreeRTOS.h"  /* pdMS_TO_TICKS 所在环境 */
#include "freertos/task.h"      /* vTaskDelay 消抖延时 */

#define DEBOUNCE_MS 25   /* 边沿检测到再次确认前的等待毫秒数 */
#define LONG_HOLD_MS 800 /* 持续按下多久算"长按"（毫秒） */

/* 注意单位：esp_timer_get_time() 返回的是【微秒】，而上面的阈值是【毫秒】。
 * 直接拿 held(µs) 去和 LONG_HOLD_MS(ms) 比，等于"按下超过 0.8ms 就算长按"，
 * 短按会立刻被当成长按。这里统一换算成微秒再比较。 */
#define LONG_HOLD_US ((uint32_t)LONG_HOLD_MS * 1000u)

/* 根据 BTN_ACTIVE_LOW 把 GPIO 电平解释为“是否按下”：低有效时 raw=0 表示按下 */
#define PRESSED(level)  (BTN_ACTIVE_LOW ? !(level) : (level))

static bool s_last_confirm = false;       /* 上一拍确认键是否处于按下逻辑电平 */
static bool s_last_back = false;        /* 上一拍返回键是否处于按下逻辑电平 */
static uint8_t s_confirm_hold_cnt = 0;  /* 确认键持续按下时的计数，用于长按兜底触发 */
static uint32_t s_confirm_down_ms = 0;  /* 确认键按下的时刻（用于算长按时长） */
static bool     s_long_reported = false;/* 长按是否已经报过（避免按住不放反复触发） */

/* 按键2（IO2）的长按状态。
 * 按键2 的短按改成"松手时上报"：否则长按会先触发一次短按（息屏），再弹睡眠确认框，
 * 屏幕上会先黑一下再亮，状态也乱。改成松手判定后，按住超过 LONG_HOLD_MS 只报长按。 */
static uint32_t s_back_down_ms = 0;         /* 按键2 按下的时刻（0 = 当前没在按） */
static bool     s_back_long_reported = false;/* 本次按压是否已经报过长按 */

/*
*********************************************************************************************************
*	函 数 名: Button_Init
*	功能说明: 配置按键GPIO为输入模式，使能内部上拉
*********************************************************************************************************
*/
void Button_Init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BTN_CONFIRM_PIN) | (1ULL << BTN_BACK_PIN), /* 两键位掩码 */
        .intr_type = GPIO_INTR_DISABLE,      /* 本实现轮询，不开 GPIO 中断 */
        .mode = GPIO_MODE_INPUT,              /* 输入读取电平 */
        .pull_down_en = GPIO_PULLDOWN_DISABLE, /* 不用下拉 */
        .pull_up_en = GPIO_PULLUP_ENABLE,     /* 内部上拉，按键接 GND 时按下为低 */
    };
    gpio_config(&io_conf);                  /* 一次性写入 GPIO 配置 */
    s_last_confirm = PRESSED(gpio_get_level(BTN_CONFIRM_PIN)); /* 读当前电平作为上一状态初值 */
    s_last_back    = PRESSED(gpio_get_level(BTN_BACK_PIN));   /* 避免上电瞬间假边沿 */
}

/*
*********************************************************************************************************
*	函 数 名: Button_GetEvent
*	功能说明: 轮询检测按键，消抖后返回单次事件
*********************************************************************************************************
*/
ButtonEvent Button_GetEvent(void)
{
    bool confirm_pressed = PRESSED(gpio_get_level(BTN_CONFIRM_PIN)); /* 本拍确认键是否按下 */
    bool back_pressed    = PRESSED(gpio_get_level(BTN_BACK_PIN));   /* 本拍返回键是否按下 */

    ButtonEvent evt = BTN_NONE;           /* 默认无事件 */

    /* 确认键：优先边沿+消抖；若已按住则用计数兜底再报一次（防漏检） */
    if (confirm_pressed) {
        if (!s_last_confirm) {            /* 由松到按：疑似上升沿（逻辑按下沿） */
            vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_MS)); /* 等待机械抖动结束 */
            if (PRESSED(gpio_get_level(BTN_CONFIRM_PIN))) { /* 仍为按下则确认有效 */
                evt = BTN_CONFIRM;
                s_confirm_down_ms = esp_timer_get_time();  /* 记录按下时刻 */
                s_long_reported = false;                    /* 新的一轮按下，允许再报长按 */
            }
        } else {
            /* 持续按住：够长就报一次长按（只报一次，松开才复位） */
            if (!s_long_reported && s_confirm_down_ms != 0) {
                uint32_t held = (uint32_t)(esp_timer_get_time() - s_confirm_down_ms);
                if (held >= LONG_HOLD_US) {
                    s_long_reported = true;
                    evt = BTN_CONFIRM_LONG;
                }
            }
            if (s_confirm_hold_cnt < 10) {  /* 持续按住：递增计数 */
                s_confirm_hold_cnt++;
                if (s_confirm_hold_cnt >= 3 && evt == BTN_NONE) { /* 连续多帧按住则再发一次确认 */
                    evt = BTN_CONFIRM;
                    s_confirm_hold_cnt = 10;   /* 封顶避免反复刷屏 */
                }
            }
        }
    } else {
        s_confirm_hold_cnt = 0;           /* 松开则清零保持计数 */
        s_confirm_down_ms = 0;            /* 松开：复位长按状态 */
        s_long_reported = false;
    }

    /* ---------- 按键2：短按 = 息屏/亮屏（松手判定），长按 = 进入睡眠模式 ---------- */
    if (!back_pressed) {
        /* 松手：这次按压期间没到长按时长，才算一次短按 */
        if (s_last_back && evt == BTN_NONE &&
            s_back_down_ms != 0 && !s_back_long_reported)
            evt = BTN_BACK;
        s_back_down_ms = 0;
        s_back_long_reported = false;
    } else if (!s_last_back) {
        /* 由松到按：消抖后记录按下时刻 */
        vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_MS));
        if (PRESSED(gpio_get_level(BTN_BACK_PIN))) {
            s_back_down_ms = esp_timer_get_time();
            s_back_long_reported = false;
        }
    } else if (evt == BTN_NONE && !s_back_long_reported && s_back_down_ms != 0) {
        /* 持续按住：够长就报一次长按，只报一次，松手才复位 */
        uint32_t held = (uint32_t)(esp_timer_get_time() - s_back_down_ms);
        if (held >= LONG_HOLD_US) {
            s_back_long_reported = true;
            evt = BTN_BACK_LONG;
        }
    }

    s_last_confirm = confirm_pressed;     /* 更新历史，供下一拍边沿判断 */
    s_last_back    = back_pressed;
    return evt;                           /* 返回本周期最多一个事件 */
}
