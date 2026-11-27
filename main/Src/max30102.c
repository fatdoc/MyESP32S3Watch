/*
 *********************************************************************************************************
 * File: max30102.c
 * Desc: MAX3010x pulse sensor driver (MAX30102 / MAX30101 pin+register compatible)
 *       using the shared hardware I2C bus.
 *       MAX30101 adds a green LED (LED3, reg 0x0E). With MAX30101_USE_GREEN=1 the
 *       driver runs multi-LED mode and outputs red+IR+green; green is used for wrist HR.
 *
 * 两种传感器共用这一个驱动，靠 max30102.h 里的 MAX30101_USE_GREEN 二选一：
 *   0 = MAX30102（只有红、红外）：SpO2 模式；网页「灯光强度」调红光+红外（两个一起变，保住血氧 R 比值）
 *   1 = MAX30101（多一颗绿光）：多 LED 模式；绿光测心率，网页「灯光强度」调绿光，红/红外固定 10mA
 * 两条路径都留在文件里（#if / #else），切换只改那一个宏，不需要删代码。
 *********************************************************************************************************
 */
#include "Inc/max30102.h"
#include "Inc/hw_i2c.h"
#include "nvs.h"          /* 灯光强度（LED 电流）持久化 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include <stdio.h>

static const char *TAG = "MAX3010x";
static uint8_t s_max30102_addr = MAX30102_ADDR_DEFAULT;
#define GREEN_DRIVE_NS     "max30102"
#define GREEN_DRIVE_KEY    "greendrive"
static int  s_green_drive_ma = 10;   /* 绿光电流 mA，网页可调（默认 10mA） */

static bool s_max30102_ready = false;
static bool s_green_only = false;   /* 当前是不是「只点绿光」测心率（MAX30101 才用） */

/* 0x1F = 回绕使能(bit4=1) + A_FULL=15。回绕关闭(0x0F)时 FIFO 一满就停，
 * 读慢了就卡死（指针 wr==rd 会被误判成空）；开回绕后 FIFO 始终滚动覆盖最新数据。 */
#define MAX30102_FIFO_CONFIG_VALUE  0x1F
#define MAX30102_MODE_SPO2_VALUE    0x03
#define MAX30102_SPO2_CONFIG_VALUE  0x27  /* 4096nA, 100sps, 411us */
#define MAX30102_LED_DRIVE_VALUE    0x32  /* 10mA（0.2mA/LSB）；原来 0x1F 只有 6.2mA，指腹信号偏弱、出结果慢 */
#define MAX30102_PILOT_DRIVE_VALUE  0x00

#define MAX30102_POWER_ON_DELAY_MS  80
#define MAX30102_PROBE_RETRY_COUNT  3

static void MAX30102_WriteReg(uint8_t reg, uint8_t val)
{
    HW_I2C_WriteReg(s_max30102_addr, reg, val);
}

static uint8_t MAX30102_ReadReg(uint8_t reg)
{
    uint8_t data = 0;
    HW_I2C_ReadReg(s_max30102_addr, reg, &data);
    return data;
}

static void MAX30102_ReadMulti(uint8_t reg, uint8_t len, uint8_t *buf)
{
    HW_I2C_ReadRegs(s_max30102_addr, reg, buf, len);
}

static uint8_t MAX30102_ReadPartIDWithAddr(uint8_t addr, esp_err_t *ret_out)
{
    uint8_t data = 0;
    esp_err_t ret = HW_I2C_ReadReg(addr, MAX30102_PART_ID, &data);
    if (ret_out) {
        *ret_out = ret;
    }
    return data;
}

static void MAX30102_LogConfig(const char *phase)
{
    ESP_LOGI(TAG,
             "%s cfg mode=0x%02X spo2=0x%02X fifo=0x%02X led(red/ir/grn)=0x%02X/0x%02X/0x%02X pilot=0x%02X multi=0x%02X/0x%02X",
             phase,
             MAX30102_ReadReg(MAX30102_MODE_CONFIG),
             MAX30102_ReadReg(MAX30102_SPO2_CONFIG),
             MAX30102_ReadReg(MAX30102_FIFO_CONFIG),
             MAX30102_ReadReg(MAX30102_LED1_PA),
             MAX30102_ReadReg(MAX30102_LED2_PA),
             MAX30102_ReadReg(MAX30102_LED3_PA),
             MAX30102_ReadReg(MAX30102_PILOT_PA),
             MAX30102_ReadReg(MAX30102_MULTI_LED1),
             MAX30102_ReadReg(MAX30102_MULTI_LED2));
}

static void MAX30102_ApplyMeasureProfile(void)
{
    MAX30102_WriteReg(MAX30102_INT_ENABLE1, 0x00);
    MAX30102_WriteReg(MAX30102_INT_ENABLE2, 0x00);

    MAX30102_WriteReg(MAX30102_FIFO_WR_PTR, 0x00);
    MAX30102_WriteReg(MAX30102_OVF_COUNTER, 0x00);
    MAX30102_WriteReg(MAX30102_FIFO_RD_PTR, 0x00);
    MAX30102_WriteReg(MAX30102_FIFO_CONFIG, MAX30102_FIFO_CONFIG_VALUE);
#if MAX30101_USE_GREEN
    /* 多LED模式：时隙1=红、时隙2=红外、时隙3=绿。FIFO 每样本 9 字节 */
    MAX30102_WriteReg(MAX30102_MODE_CONFIG, MAX30102_MODE_MULTILED);
    MAX30102_WriteReg(MAX30102_MULTI_LED1,
                      (MAX30102_SLOT_LED2 << 4) | MAX30102_SLOT_LED1);
    MAX30102_WriteReg(MAX30102_MULTI_LED2, MAX30102_SLOT_LED3);
    MAX30102_WriteReg(MAX30102_LED3_PA, ((uint8_t)(s_green_drive_ma * 5)));  /* 绿光跟网页滑块 */
    MAX30102_WriteReg(MAX30102_LED1_PA, MAX30102_LED_DRIVE_VALUE);           /* 红/红外固定 10mA */
    MAX30102_WriteReg(MAX30102_LED2_PA, MAX30102_LED_DRIVE_VALUE);
#else
    MAX30102_WriteReg(MAX30102_MODE_CONFIG, MAX30102_MODE_SPO2_VALUE);
    MAX30102_WriteReg(MAX30102_MULTI_LED1, 0x00);
    MAX30102_WriteReg(MAX30102_MULTI_LED2, 0x00);
    /* MAX30102：LED1=红光、LED2=红外，都用网页那档电流（0.2mA/LSB，所以 ×5）。
     * 两个一起变是为了保住 SpO2 的 R = (AC红/DC红)/(AC红外/DC红外) 比值，
     * 只调红光会让血氧随亮度漂。 */
    MAX30102_WriteReg(MAX30102_LED1_PA, (uint8_t)(s_green_drive_ma * 5));
    MAX30102_WriteReg(MAX30102_LED2_PA, (uint8_t)(s_green_drive_ma * 5));
#endif
    MAX30102_WriteReg(MAX30102_SPO2_CONFIG, MAX30102_SPO2_CONFIG_VALUE);
    MAX30102_WriteReg(MAX30102_PILOT_PA, MAX30102_PILOT_DRIVE_VALUE);

    (void)MAX30102_ReadReg(MAX30102_INT_STATUS1);
    (void)MAX30102_ReadReg(MAX30102_INT_STATUS2);
}

void MAX30102_Init(void)
{
    s_max30102_ready = false;
    ESP_LOGI(TAG, "MAX3010x init start");

    esp_err_t i2c_ret = HW_I2C_Init();
    if (i2c_ret != ESP_OK) {
        ESP_LOGE(TAG, "hardware I2C init failed: %d", i2c_ret);
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(MAX30102_POWER_ON_DELAY_MS));

    bool probe1 = false;
    bool probe2 = false;
    for (int retry = 0; retry < MAX30102_PROBE_RETRY_COUNT; retry++) {
        if (retry > 0) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        probe1 = HW_I2C_ProbeDevice(MAX30102_ADDR_DEFAULT);
        probe2 = HW_I2C_ProbeDevice(MAX30102_ADDR_ALT);
        if (probe1 || probe2) {
            break;
        }
    }

    ESP_LOGI(TAG, "addr 0x%02X probe=%s", MAX30102_ADDR_DEFAULT, probe1 ? "ACK" : "NOACK");
    ESP_LOGI(TAG, "addr 0x%02X probe=%s", MAX30102_ADDR_ALT, probe2 ? "ACK" : "NOACK");

    esp_err_t id_ret1 = ESP_FAIL;
    esp_err_t id_ret2 = ESP_FAIL;
    uint8_t id1 = probe1 ? MAX30102_ReadPartIDWithAddr(MAX30102_ADDR_DEFAULT, &id_ret1) : 0;
    uint8_t id2 = probe2 ? MAX30102_ReadPartIDWithAddr(MAX30102_ADDR_ALT, &id_ret2) : 0;

    if (probe1) {
        ESP_LOGI(TAG, "addr 0x%02X PartID=0x%02X ret=%d", MAX30102_ADDR_DEFAULT, id1, id_ret1);
    }
    if (probe2) {
        ESP_LOGI(TAG, "addr 0x%02X PartID=0x%02X ret=%d", MAX30102_ADDR_ALT, id2, id_ret2);
    }

    if (id1 == MAX30102_PART_ID_VAL && id_ret1 == ESP_OK) {
        s_max30102_addr = MAX30102_ADDR_DEFAULT;
    } else if (id2 == MAX30102_PART_ID_VAL && id_ret2 == ESP_OK) {
        s_max30102_addr = MAX30102_ADDR_ALT;
    } else {
        ESP_LOGE(TAG, "MAX3010x not found (expected PartID=0x%02X)", MAX30102_PART_ID_VAL);
        ESP_LOGE(TAG, "check power, SCL/SDA wiring, pull-ups, and ADDR pin");
        return;
    }

    ESP_LOGI(TAG, "use addr 0x%02X", s_max30102_addr);

    MAX30102_WriteReg(MAX30102_MODE_CONFIG, 0x40);
    vTaskDelay(pdMS_TO_TICKS(10));

    /* 先把网页调过的 LED 电流从 NVS 恢复，再套测量配置：
     * 否则 ApplyMeasureProfile 会用默认 10mA 把上次的设置盖掉。
     * MAX30101 下这是绿光电流，MAX30102 下是红光/红外电流。 */
    {
        nvs_handle_t h;
        if (nvs_open(GREEN_DRIVE_NS, NVS_READONLY, &h) == ESP_OK) {
            uint8_t v = 0;
            if (nvs_get_u8(h, GREEN_DRIVE_KEY, &v) == ESP_OK && v >= 5 && v <= 20)
                s_green_drive_ma = (int)v;
            nvs_close(h);
        }
    }

    MAX30102_ApplyMeasureProfile();
    s_max30102_ready = true;
    MAX30102_LogConfig("init");
    ESP_LOGI(TAG, "MAX3010x init done");
}

static void MAX30102_ReadFIFO(uint32_t *red, uint32_t *ir, uint32_t *green)
{
    if (green) *green = 0;
    if (!s_max30102_ready) {
        if (red) *red = 0;
        if (ir) *ir = 0;
        return;
    }

#if MAX30101_USE_GREEN
    uint8_t buf[9];
    MAX30102_ReadMulti(MAX30102_FIFO_DATA, 9, buf);

    *red = ((uint32_t)buf[0] << 16) | ((uint32_t)buf[1] << 8) | buf[2];
    *ir  = ((uint32_t)buf[3] << 16) | ((uint32_t)buf[4] << 8) | buf[5];
    if (green)
        *green = ((uint32_t)buf[6] << 16) | ((uint32_t)buf[7] << 8) | buf[8];

    *red &= 0x3FFFF;
    *ir  &= 0x3FFFF;
    if (green) *green &= 0x3FFFF;
#else
    uint8_t buf[6];
    MAX30102_ReadMulti(MAX30102_FIFO_DATA, 6, buf);

    *red = ((uint32_t)buf[0] << 16) | ((uint32_t)buf[1] << 8) | buf[2];
    *ir = ((uint32_t)buf[3] << 16) | ((uint32_t)buf[4] << 8) | buf[5];

    *red &= 0x3FFFF;
    *ir &= 0x3FFFF;
#endif
}

static uint8_t MAX30102_GetFIFOAvailable(void)
{
    if (!s_max30102_ready) {
        return 0;
    }

    uint8_t wr = MAX30102_ReadReg(MAX30102_FIFO_WR_PTR);
    uint8_t rd = MAX30102_ReadReg(MAX30102_FIFO_RD_PTR);

    if (wr == rd) {
        /* 读写指针相同：可能是"空"，也可能是"满"（满时会溢出）。
         * 溢出计数器 >0 说明 FIFO 其实满着，返回 32 让上层把数据读走。 */
        uint8_t ov = MAX30102_ReadReg(MAX30102_OVF_COUNTER);
        return (ov > 0) ? 32u : 0u;
    }
    return (wr > rd) ? (uint8_t)(wr - rd) : (uint8_t)(32 - rd + wr);
}

static void MAX30102_ClearFIFO(void)
{
    MAX30102_WriteReg(MAX30102_FIFO_WR_PTR, 0x00);
    MAX30102_WriteReg(MAX30102_OVF_COUNTER, 0x00);
    MAX30102_WriteReg(MAX30102_FIFO_RD_PTR, 0x00);
}

uint8_t MAX30102_GetPartID(void)
{
    return MAX30102_ReadReg(MAX30102_PART_ID);
}

void MAX30102_ReadFifo(MAX30102_FifoData *data)
{
    if (data == NULL) {
        return;
    }

    uint32_t red = 0;
    uint32_t ir = 0;
    uint32_t green = 0;
    MAX30102_ReadFIFO(&red, &ir, &green);
    data->red = red;
    data->ir = ir;
    data->green = green;
}

uint8_t MAX30102_GetNumSamples(void)
{
    return MAX30102_GetFIFOAvailable();
}

void MAX30102_ClearFifo(void)
{
    MAX30102_ClearFIFO();
}

void MAX30102_StartMeasurement(void)
{
    if (!s_max30102_ready) {
        return;
    }

    MAX30102_WriteReg(MAX30102_MODE_CONFIG, 0x40);
    vTaskDelay(pdMS_TO_TICKS(10));

    MAX30102_ApplyMeasureProfile();
    MAX30102_LogConfig("start");
}

/** 按测量目标开关 LED：心率只点绿光，血氧只点红+红外。
 *  必须在 MAX30102_StartMeasurement() 之后调用——它会重新写一遍所有 LED 电流。 */
void MAX30102_SetGreenOnly(bool green_only)
{
    if (!s_max30102_ready)
        return;
    s_green_only = green_only;

#if MAX30101_USE_GREEN
    MAX30102_WriteReg(MAX30102_LED1_PA, green_only ? 0x00 : MAX30102_LED_DRIVE_VALUE);
    MAX30102_WriteReg(MAX30102_LED2_PA, green_only ? 0x00 : MAX30102_LED_DRIVE_VALUE);
    MAX30102_WriteReg(MAX30102_LED3_PA, green_only ? ((uint8_t)(s_green_drive_ma * 5)) : 0x00);
    /* 切完 LED 把 FIFO 指针清掉：丢掉切换瞬间采样到的旧配置数据，
     * 否则窗口里会混进上一个模式的样本（dcIR 从两千多慢慢衰减就是这现象）。 */
    MAX30102_ClearFIFO();
    /* 读回校验：写寄存器失败时这里能看出来 */
    ESP_LOGI(TAG, "LED: %s  readback red=0x%02X ir=0x%02X grn=0x%02X",
             green_only ? "只绿光(心率)" : "红+红外(血氧)",
             MAX30102_ReadReg(MAX30102_LED1_PA),
             MAX30102_ReadReg(MAX30102_LED2_PA),
             MAX30102_ReadReg(MAX30102_LED3_PA));
#else
    (void)green_only;
#endif
}

/* 把电流写进寄存器（不碰 NVS）。绿光模式只在“只点绿光测心率”时改 LED3，
 * 测血氧时别把熄着的绿光点亮。 */
static void max30102_apply_led_current(int ma)
{
    if (!s_max30102_ready)
        return;
#if MAX30101_USE_GREEN
    if (s_green_only)
        MAX30102_WriteReg(MAX30102_LED3_PA, (uint8_t)(ma * 5));
#else
    MAX30102_WriteReg(MAX30102_LED1_PA, (uint8_t)(ma * 5));   /* 红光 */
    MAX30102_WriteReg(MAX30102_LED2_PA, (uint8_t)(ma * 5));   /* 红外 */
#endif
}

/* 自动增益用：只改运行时电流，不写 NVS，避免把网页里设的值改掉 */
void MAX30102_SetLedMaRuntime(int ma)
{
    if (ma < 5) ma = 5;
    if (ma > 20) ma = 20;
    if (s_green_drive_ma == ma)
        return;
    s_green_drive_ma = ma;
    max30102_apply_led_current(ma);
    ESP_LOGW(TAG, "LED 电流自动调整：%dmA（reg=0x%02X）", ma, (unsigned)(ma * 5));
}

/* LED 电流 mA：5~20，0.2mA/LSB（寄存器值 = mA × 5）。
 * MAX30101 下写绿光灯（LED3），MAX30102 下写红光/红外（LED1/LED2）。
 * 改完写 NVS，重启保留，并且立刻写进寄存器，不用等下一次开始测量。 */
void MAX30102_SetGreenDriveMa(int ma)
{
    if (ma < 5) ma = 5;
    if (ma > 20) ma = 20;
    if (s_green_drive_ma == ma)
        return;
    s_green_drive_ma = ma;

    nvs_handle_t h;
    if (nvs_open(GREEN_DRIVE_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, GREEN_DRIVE_KEY, (uint8_t)ma);
        nvs_commit(h);
        nvs_close(h);
    }

    max30102_apply_led_current(ma);
    ESP_LOGI(TAG, "LED 电流：%dmA（reg=0x%02X）", ma, (unsigned)(ma * 5));
}

int MAX30102_GetGreenDriveMa(void)
{
    return s_green_drive_ma;
}

void MAX30102_Shutdown(void)
{
    uint8_t mode = MAX30102_ReadReg(MAX30102_MODE_CONFIG);
    MAX30102_WriteReg(MAX30102_MODE_CONFIG, (uint8_t)(mode | 0x80));
}

void MAX30102_Wakeup(void)
{
    uint8_t mode = MAX30102_ReadReg(MAX30102_MODE_CONFIG);
    MAX30102_WriteReg(MAX30102_MODE_CONFIG, (uint8_t)(mode & (uint8_t)~0x80));
    vTaskDelay(pdMS_TO_TICKS(2));
    MAX30102_WriteReg(MAX30102_MODE_CONFIG, MAX30102_MODE_SPO2_VALUE);
}

void MAX30102_DebugFifoStatus(void)
{
    if (!s_max30102_ready) {
        ESP_LOGW(TAG, "MAX3010x not ready");
        return;
    }

    uint8_t wr = MAX30102_ReadReg(MAX30102_FIFO_WR_PTR);
    uint8_t rd = MAX30102_ReadReg(MAX30102_FIFO_RD_PTR);
    uint8_t ov = MAX30102_ReadReg(MAX30102_OVF_COUNTER);
    uint8_t id = MAX30102_ReadReg(MAX30102_PART_ID);
    uint8_t mode = MAX30102_ReadReg(MAX30102_MODE_CONFIG);
    uint8_t spo2 = MAX30102_ReadReg(MAX30102_SPO2_CONFIG);
    uint8_t fifo = MAX30102_ReadReg(MAX30102_FIFO_CONFIG);
    uint8_t led1 = MAX30102_ReadReg(MAX30102_LED1_PA);
    uint8_t led2 = MAX30102_ReadReg(MAX30102_LED2_PA);
    uint8_t led3 = MAX30102_ReadReg(MAX30102_LED3_PA);

    ESP_LOGI(TAG,
             "PartID=0x%02X FIFO wr=%u rd=%u ovf=%u mode=0x%02X spo2=0x%02X fifoCfg=0x%02X led(red/ir/grn)=0x%02X/0x%02X/0x%02X",
             id, wr, rd, ov, mode, spo2, fifo, led1, led2, led3);
}

bool MAX30102_IsReady(void)
{
    return s_max30102_ready;
}
