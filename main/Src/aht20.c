/*
 * AHT20 温湿度传感器驱动（使用工程统一硬件 I2C 库 hw_i2c）。
 *
 * 流程（AHT20 数据手册）：
 *  1) 上电后等 40ms，读状态字节；bit3=0 表示未校准，发 0xBE 0x08 0x00 再等 10ms。
 *  2) 触发测量：写 0xAC 0x33 0x00，等 80ms。
 *  3) 读 6 字节：状态 + 湿度 20bit + 温度 20bit。
 *     humidity = raw_h / 2^20 * 100 %RH，temp = raw_t / 2^20 * 200 - 50 ℃。
 */
#include "Inc/aht20.h"
#include "Inc/hw_i2c.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "AHT20";
static bool s_aht20_ready = false;

#define AHT20_POWER_ON_DELAY_MS   40
#define AHT20_MEASURE_DELAY_MS    80
#define AHT20_BUSY_BIT            0x80
#define AHT20_CALIB_BIT           0x08

void AHT20_Init(void)
{
    s_aht20_ready = false;
    ESP_LOGI(TAG, "=== AHT20 初始化开始 ===");

    if (HW_I2C_Init() != ESP_OK) {
        ESP_LOGE(TAG, "硬件 I2C 初始化失败");
        return;
    }

    /* 上电稳定后再访问；数据手册要求 >40ms */
    vTaskDelay(pdMS_TO_TICKS(AHT20_POWER_ON_DELAY_MS));

    if (!HW_I2C_ProbeDevice(AHT20_SLAVE_ADDR)) {
        ESP_LOGE(TAG, "设备 0x%02X 未应答（检查供电/SCL/SDA/上拉）", AHT20_SLAVE_ADDR);
        return;
    }

    uint8_t status = 0;
    if (HW_I2C_ReadRaw(AHT20_SLAVE_ADDR, &status, 1) != ESP_OK) {
        ESP_LOGE(TAG, "读状态失败");
        return;
    }
    ESP_LOGI(TAG, "状态 0x%02X", status);

    if ((status & AHT20_CALIB_BIT) == 0) {
        uint8_t cmd[3] = { 0xBE, 0x08, 0x00 };   /* 校准初始化命令 */
        HW_I2C_WriteRaw(AHT20_SLAVE_ADDR, cmd, sizeof(cmd));
        vTaskDelay(pdMS_TO_TICKS(10));
        ESP_LOGW(TAG, "传感器未校准，已发送校准命令");
    }

    s_aht20_ready = true;
    ESP_LOGI(TAG, "=== AHT20 初始化完成 ===");
}

bool AHT20_IsReady(void)
{
    if (!s_aht20_ready) {
        return false;
    }
    return HW_I2C_ProbeDevice(AHT20_SLAVE_ADDR);
}

bool AHT20_Read(float *temp_c, float *humidity)
{
    if (!s_aht20_ready) {
        return false;
    }

    uint8_t cmd[3] = { 0xAC, 0x33, 0x00 };       /* 触发测量（带温湿度） */
    if (HW_I2C_WriteRaw(AHT20_SLAVE_ADDR, cmd, sizeof(cmd)) != ESP_OK) {
        ESP_LOGW(TAG, "触发测量失败");
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(AHT20_MEASURE_DELAY_MS));

    uint8_t buf[6] = { 0 };
    for (int attempt = 0; attempt < 3; attempt++) {
        if (HW_I2C_ReadRaw(AHT20_SLAVE_ADDR, buf, sizeof(buf)) != ESP_OK) {
            ESP_LOGW(TAG, "读数据失败（第 %d/3 次）", attempt + 1);
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if ((buf[0] & AHT20_BUSY_BIT) == 0) {
            break;
        }
        /* 还在忙：稍等再读 */
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    if ((buf[0] & AHT20_BUSY_BIT) != 0) {
        ESP_LOGW(TAG, "传感器持续忙，放弃本次测量");
        return false;
    }

    uint32_t raw_h = ((uint32_t)buf[1] << 16) | ((uint32_t)buf[2] << 8) | (uint32_t)buf[3];
    raw_h >>= 4;                                  /* 高 20 位为湿度 */
    uint32_t raw_t = (((uint32_t)buf[3] & 0x0F) << 16) | ((uint32_t)buf[4] << 8) | (uint32_t)buf[5];

    if (temp_c != NULL) {
        *temp_c = (float)raw_t * 200.0f / 1048576.0f - 50.0f;
    }
    if (humidity != NULL) {
        *humidity = (float)raw_h * 100.0f / 1048576.0f;
    }
    return true;
}
