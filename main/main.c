/*
 * ESP-IDF 入口。完整模块说明与调参见 AI_Read.md。
 * 1) HW_I2C_Init — 总线互斥与引脚配置
 * 2) LCD_DEMO — UI、sensor_task、计步、MQTT 等
 */
#include "lcd_demo.h"       /* 主流程：外设、UI、sensor_task */
#include "Inc/hw_i2c.h"     /* 统一 I2C 总线，须先于各从机驱动 */
#include "Inc/rtc_rx8130.h" /* 外部 RTC：开机先用它校准系统时间 */
#include "esp_log.h"        /* ESP_LOGI/E 日志 */
#include <stdlib.h>         /* setenv */
#include <time.h>           /* tzset */

/** ESP-IDF 应用入口：芯片上电后由启动代码调用本函数 */
void app_main(void)
{
    /* 时区是北京时间*/
    setenv("TZ", "CST-8", 1);
    tzset();
    /* 两路 1Hz 周期性调试打点降到 WARN：
     *   MPU6050 —— 每秒一条六轴原始值
     *   STEPDBG —— 每秒一条计步中间量（hp/armed/idle/gyro_hp）
     * 每条都是 printf 格式化 + UART 阻塞发送，115200 下约 6~8ms；常开等于常年占 1% 以上 CPU，
     * 且与功能无关。要排查时把对应 TAG 改回 ESP_LOG_INFO 即可恢复。 */
    esp_log_level_set("MPU6050", ESP_LOG_WARN);
    esp_log_level_set("STEPDBG", ESP_LOG_WARN);
    ESP_LOGI("MAIN", "Init HW I2C...");  /* 串口打印，确认进入 app_main */
    if (HW_I2C_Init() != ESP_OK) {       /* 初始化 I2C0 主机与互斥锁 */
        ESP_LOGE("MAIN", "HW I2C init failed"); /* 失败时打印错误 */
        return;                          /* 不继续跑 UI，避免后续 I2C 崩溃 */
    }
    /* 外部 RTC 在独立总线（IO10/IO11）：先把 RTC 时间灌进系统时间，
     * 这样 UI 一起来显示的就是正确时间；WiFi 校时成功后会再写回 RTC。 */
    RTC_Init();
    RTC_SyncToSystem();
    LCD_DEMO();                          /* 初始化屏、触摸、LVGL、任务与主循环 */
}
