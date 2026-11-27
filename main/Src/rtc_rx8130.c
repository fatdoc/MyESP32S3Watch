/* EPSON RX8130CE 实时时钟驱动（独立 I2C 总线 IO10/IO11，地址 0x32） */
#include "Inc/rtc_rx8130.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <sys/time.h>
#include <string.h>

static const char *TAG = "RX8130";

/* 寄存器地址（与参考工程 RTCManager 一致） */
#define REG_CHARGE  0x08   /* 充电控制：写 0 关闭充电 */
#define REG_SEC     0x10
#define REG_MIN     0x11
#define REG_HOUR    0x12
#define REG_WEEK    0x13
#define REG_DAY     0x14
#define REG_MON     0x15
#define REG_YEAR    0x16
#define REG_FLAG    0x1E
#define REG_CTRL    0x1F

static bool s_rtc_ok;      /* 芯片是否应答 */

static uint8_t bcd2dec(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t dec2bcd(uint8_t v) { return (uint8_t)((v / 10) << 4) | (uint8_t)(v % 10); }

static esp_err_t rtc_write(uint8_t reg, uint8_t val)
{
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (RTC_I2C_ADDR << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_write_byte(cmd, val, true);
    i2c_master_stop(cmd);
    esp_err_t ret = i2c_master_cmd_begin(RTC_I2C_NUM, cmd, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(cmd);
    return ret;
}

static esp_err_t rtc_read(uint8_t reg, uint8_t *buf, size_t len)
{
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (RTC_I2C_ADDR << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_stop(cmd);
    esp_err_t ret = i2c_master_cmd_begin(RTC_I2C_NUM, cmd, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(cmd);
    if (ret != ESP_OK)
        return ret;

    vTaskDelay(pdMS_TO_TICKS(1));

    cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (RTC_I2C_ADDR << 1) | I2C_MASTER_READ, true);
    if (len > 1)
        i2c_master_read(cmd, buf, len - 1, I2C_MASTER_ACK);
    i2c_master_read_byte(cmd, buf + len - 1, I2C_MASTER_NACK);
    i2c_master_stop(cmd);
    ret = i2c_master_cmd_begin(RTC_I2C_NUM, cmd, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(cmd);
    return ret;
}

/* 扫描 RTC 总线，打印找到的所有设备地址（排查用：区分“没芯片”和“地址不对”） */
static void rtc_scan_bus(void)
{
    ESP_LOGW(TAG, "扫描 I2C 总线（0x08~0x77）...");
    int found = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        i2c_cmd_handle_t cmd = i2c_cmd_link_create();
        i2c_master_start(cmd);
        i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
        i2c_master_stop(cmd);
        esp_err_t ret = i2c_master_cmd_begin(RTC_I2C_NUM, cmd, pdMS_TO_TICKS(20));
        i2c_cmd_link_delete(cmd);
        if (ret == ESP_OK) {
            ESP_LOGW(TAG, "  找到设备 0x%02X", addr);
            found++;
        }
    }
    if (found == 0)
        ESP_LOGW(TAG, "  总线上没有任何设备（查接线/焊接/上拉电阻）");
    else
        ESP_LOGW(TAG, "  共 %d 个设备", found);
}

void RTC_Init(void)
{
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = RTC_SDA_IO,
        .scl_io_num = RTC_SCL_IO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = RTC_FREQ_HZ,
    };

    esp_err_t ret = i2c_param_config(RTC_I2C_NUM, &conf);
    if (ret == ESP_OK)
        ret = i2c_driver_install(RTC_I2C_NUM, conf.mode, 0, 0, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "I2C 初始化失败: %d", ret);
        s_rtc_ok = false;
        return;
    }

    /* 探测：读一个状态寄存器，有 ACK 说明芯片在总线上 */
    uint8_t flag = 0;
    esp_err_t probe = rtc_read(REG_FLAG, &flag, 1);
    if (probe != ESP_OK) {
        ESP_LOGW(TAG, "未检测到 RX8130CE（SCL=%d SDA=%d），读 0x1E 返回 %s (0x%X)",
                 RTC_SCL_IO, RTC_SDA_IO, esp_err_to_name(probe), probe);
        rtc_scan_bus();
        s_rtc_ok = false;
        return;
    }

    rtc_write(REG_CHARGE, 0x00);   /* 关闭充电位 */
    rtc_write(REG_FLAG, 0x00);     /* 清除掉电/停振标志，恢复走时 */

    s_rtc_ok = true;
    ESP_LOGI(TAG, "RX8130CE 就绪（SCL=%d SDA=%d）", RTC_SCL_IO, RTC_SDA_IO);
}

bool RTC_IsAvailable(void)
{
    return s_rtc_ok;
}

bool RTC_SyncToSystem(void)
{
    if (!s_rtc_ok)
        return false;

    /* RX8130 只有整秒寄存器。如果直接读“当前这一秒”去 settimeofday，
     * 秒内的小数部分会被截掉，系统时间就会永久比真实时间慢 0~1 秒
     * （用户看到的就是“每次校准都慢 1 秒”）。
     * 这里先等 RTC 秒寄存器跳变，在秒边界上再设置系统时间，误差可以压到几毫秒。 */
    uint8_t sec_reg = 0;
    if (rtc_read(REG_SEC, &sec_reg, 1) != ESP_OK)
        return false;
    uint8_t sec0 = sec_reg & 0x7F;

    TickType_t start = xTaskGetTickCount();
    while ((sec_reg & 0x7F) == sec0) {
        if ((TickType_t)(xTaskGetTickCount() - start) > pdMS_TO_TICKS(1300))
            break;   /* 1.3 秒还没跳变：退回按当前值校准 */
        vTaskDelay(pdMS_TO_TICKS(5));
        if (rtc_read(REG_SEC, &sec_reg, 1) != ESP_OK)
            return false;
    }

    uint8_t d[7];
    if (rtc_read(REG_SEC, d, 7) != ESP_OK)
        return false;

    int sec   = bcd2dec(d[0] & 0x7F);
    int min   = bcd2dec(d[1] & 0x7F);
    int hour  = bcd2dec(d[2] & 0x3F);
    int day   = bcd2dec(d[4] & 0x3F);
    int month = bcd2dec(d[5] & 0x1F);
    int year  = bcd2dec(d[6]);

    /* 掉电后 RTC 里是无效值，直接丢掉，等 WiFi 校时 */
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || min > 59 || sec > 59) {
        ESP_LOGW(TAG, "RTC 时间无效: %02d-%02d-%02d %02d:%02d:%02d", year, month, day, hour, min, sec);
        return false;
    }

    struct tm tmv;
    memset(&tmv, 0, sizeof(tmv));
    tmv.tm_year = year + 100;   /* 2000+ */
    tmv.tm_mon  = month - 1;
    tmv.tm_mday = day;
    tmv.tm_hour = hour;
    tmv.tm_min  = min;
    tmv.tm_sec  = sec;
    tmv.tm_isdst = 0;

    /* 刚检测到秒跳变，边界已过去最多几毫秒；补 3ms 让系统时间贴合秒边界 */
    struct timeval tv = { .tv_sec = mktime(&tmv), .tv_usec = 3000 };
    if (tv.tv_sec <= 0)
        return false;
    if (settimeofday(&tv, NULL) != 0)
        return false;

    ESP_LOGI(TAG, "系统时间已由 RTC 校准: 20%02d-%02d-%02d %02d:%02d:%02d", year, month, day, hour, min, sec);
    return true;
}

bool RTC_SyncFromSystem(void)
{
    if (!s_rtc_ok)
        return false;

    /* 写 RTC 也等到系统时间的整秒边界，否则写进去的是“当前秒”，
     * 秒内小数被丢掉，下次读回来又会慢最多 1 秒。 */
    struct timeval tv;
    gettimeofday(&tv, NULL);
    if (tv.tv_usec > 5000) {
        int wait_ms = 1000 - (int)(tv.tv_usec / 1000) + 2;
        if (wait_ms > 0)
            vTaskDelay(pdMS_TO_TICKS(wait_ms));
    }

    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);

    uint8_t d[7];
    d[0] = dec2bcd((uint8_t)tmv.tm_sec);
    d[1] = dec2bcd((uint8_t)tmv.tm_min);
    d[2] = dec2bcd((uint8_t)tmv.tm_hour);
    d[3] = dec2bcd((uint8_t)(tmv.tm_wday == 0 ? 7 : tmv.tm_wday));   /* 周日在 RX8130 里是 7 */
    d[4] = dec2bcd((uint8_t)tmv.tm_mday);
    d[5] = dec2bcd((uint8_t)(tmv.tm_mon + 1));
    d[6] = dec2bcd((uint8_t)((tmv.tm_year + 1900) % 100));

    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (RTC_I2C_ADDR << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, REG_SEC, true);
    i2c_master_write(cmd, d, sizeof(d), true);
    i2c_master_stop(cmd);
    esp_err_t ret = i2c_master_cmd_begin(RTC_I2C_NUM, cmd, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(cmd);

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "写入 RTC 失败: %d", ret);
        return false;
    }
    return true;
}
