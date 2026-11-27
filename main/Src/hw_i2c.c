/* 硬件 I2C 读写封装：工程唯一总线层，带互斥保护多任务并发 */
#include "../Inc/hw_i2c.h"      /* HW_I2C_* 声明与引脚宏 */
#include "esp_log.h"            /* ESP_LOGI/W/E */
#include "freertos/task.h"      /* vTaskDelay */
#include "freertos/semphr.h"    /* 互斥量 API */

static const char *TAG = "HW_I2C";              /* 日志标签字符串 */
static bool s_i2c_initialized = false;         /* 是否已安装驱动，防重复 init */
static SemaphoreHandle_t s_bus_mutex;          /* 总线互斥，NULL 表示尚未创建 */

/** 获取总线互斥锁（懒创建 mutex） */
static void i2c_bus_lock(void)
{
    if (s_bus_mutex == NULL) {                 /* 首次调用时创建 */
        s_bus_mutex = xSemaphoreCreateMutex(); /* FreeRTOS 互斥量 */
    }
    if (s_bus_mutex != NULL) {                 /* 创建成功才等待 */
        (void)xSemaphoreTake(s_bus_mutex, portMAX_DELAY); /* 永久等待直到占有总线 */
    }
}

/** 释放总线互斥锁 */
static void i2c_bus_unlock(void)
{
    if (s_bus_mutex != NULL) {                 /* 已创建才释放 */
        xSemaphoreGive(s_bus_mutex);           /* 归还互斥量 */
    }
}

/** 配置并安装 I2C 主机；已初始化则直接返回 OK */
esp_err_t HW_I2C_Init(void)
{
    i2c_bus_lock();                            /* 多任务下保护 init 流程 */
    if (s_i2c_initialized) {                   /* 已 init 过 */
        i2c_bus_unlock();                      /* 先解锁再返回 */
        ESP_LOGW(TAG, "I2C already initialized"); /* 提示重复调用 */
        return ESP_OK;                         /* 视为成功（幂等） */
    }

    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,               /* 主机模式 */
        .sda_io_num = HW_I2C_SDA_IO,          /* SDA 引脚号 */
        .scl_io_num = HW_I2C_SCL_IO,          /* SCL 引脚号 */
        .sda_pullup_en = GPIO_PULLUP_ENABLE,  /* SDA 内部上拉 */
        .scl_pullup_en = GPIO_PULLUP_ENABLE,  /* SCL 内部上拉 */
        .master.clk_speed = HW_I2C_FREQ_HZ,   /* SCL 频率 Hz */
    };

    esp_err_t ret = i2c_param_config(HW_I2C_NUM, &conf); /* 写入控制器参数 */
    if (ret != ESP_OK) {                       /* 参数非法或硬件错误 */
        ESP_LOGE(TAG, "I2C param config failed: %d", ret);
        i2c_bus_unlock();
        return ret;                            /* 向上返回错误码 */
    }

    ret = i2c_driver_install(HW_I2C_NUM, conf.mode, 0, 0, 0); /* 安装驱动，无 RX/TX 队列 */
    if (ret != ESP_OK) {                       /* 例如资源占用失败 */
        ESP_LOGE(TAG, "I2C driver install failed: %d", ret);
        i2c_bus_unlock();
        return ret;
    }

    s_i2c_initialized = true;                  /* 标记完成 */
    ESP_LOGI(TAG, "HW I2C init ok (SCL=%d, SDA=%d, %dkHz)",
             HW_I2C_SCL_IO, HW_I2C_SDA_IO, HW_I2C_FREQ_HZ / 1000); /* 打印关键参数 */
    i2c_bus_unlock();
    return ESP_OK;                             /* 成功 */
}

/** I2C 写单寄存器单字节 */
esp_err_t HW_I2C_WriteReg(uint8_t dev_addr, uint8_t reg_addr, uint8_t data)
{
    i2c_bus_lock();                            /* 独占总线 */
    i2c_cmd_handle_t cmd = i2c_cmd_link_create(); /* 分配命令链表 */
    i2c_master_start(cmd);                     /* START 条件 */
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_WRITE, true); /* 7 位地址+写位，要 ACK */
    i2c_master_write_byte(cmd, reg_addr, true); /* 目标寄存器索引 */
    i2c_master_write_byte(cmd, data, true);  /* 写入数据字节 */
    i2c_master_stop(cmd);                      /* STOP 条件 */

    esp_err_t ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(1000)); /* 执行事务，1s 超时 */
    i2c_cmd_link_delete(cmd);                  /* 释放命令内存 */
    i2c_bus_unlock();
    return ret;                                /* 返回 ESP_OK 或 NOACK 等 */
}

/** I2C 随机读：先写 reg 再读 1 字节 */
esp_err_t HW_I2C_ReadReg(uint8_t dev_addr, uint8_t reg_addr, uint8_t *data)
{
    i2c_bus_lock();
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_WRITE, true); /* 写方向发寄存器地址 */
    i2c_master_write_byte(cmd, reg_addr, true);
    i2c_master_stop(cmd);

    esp_err_t ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(1000)); /* 完成写阶段 */
    i2c_cmd_link_delete(cmd);

    if (ret != ESP_OK) {                       /* 写阶段失败 */
        i2c_bus_unlock();
        return ret;
    }

    vTaskDelay(pdMS_TO_TICKS(1));             /* 部分从机需要间隔 */

    cmd = i2c_cmd_link_create();               /* 新建读阶段命令 */
    i2c_master_start(cmd);                     /* 重复 START */
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_READ, true); /* 读方向 */
    i2c_master_read_byte(cmd, data, I2C_MASTER_NACK); /* 读 1 字节并 NACK */
    i2c_master_stop(cmd);

    ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(1000)); /* 执行读阶段 */
    i2c_cmd_link_delete(cmd);
    i2c_bus_unlock();
    return ret;
}

/** 从 reg 起连续读 len 字节 */
esp_err_t HW_I2C_ReadRegs(uint8_t dev_addr, uint8_t reg_addr, uint8_t *data, size_t len)
{
    if (len == 0) {                            /* 无意义调用 */
        return ESP_ERR_INVALID_ARG;
    }
    i2c_bus_lock();
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg_addr, true); /* 起始寄存器 */
    i2c_master_stop(cmd);

    esp_err_t ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(1000));
    i2c_cmd_link_delete(cmd);

    if (ret != ESP_OK) {
        i2c_bus_unlock();
        return ret;
    }

    vTaskDelay(pdMS_TO_TICKS(1));

    cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_READ, true);

    if (len > 1) {                             /* 多字节时前 n-1 个 ACK */
        i2c_master_read(cmd, data, len - 1, I2C_MASTER_ACK);
    }
    i2c_master_read_byte(cmd, data + len - 1, I2C_MASTER_NACK); /* 最后一字节 NACK */
    i2c_master_stop(cmd);

    ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(1000));
    i2c_cmd_link_delete(cmd);
    i2c_bus_unlock();
    return ret;
}

/** 从 reg 起连续写 len 字节 */
esp_err_t HW_I2C_WriteRegs(uint8_t dev_addr, uint8_t reg_addr, const uint8_t *data, size_t len)
{
    i2c_bus_lock();
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg_addr, true);
    i2c_master_write(cmd, (uint8_t *)data, len, true); /* 连续写数据区 */
    i2c_master_stop(cmd);

    esp_err_t ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(1000));
    i2c_cmd_link_delete(cmd);
    i2c_bus_unlock();
    return ret;
}

/** 无寄存器地址的裸读（AHT20 这类命令式器件：写命令后直接读数据） */
esp_err_t HW_I2C_ReadRaw(uint8_t dev_addr, uint8_t *data, size_t len)
{
    if (len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    i2c_bus_lock();
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_READ, true); /* 直接读方向 */

    if (len > 1) {
        i2c_master_read(cmd, data, len - 1, I2C_MASTER_ACK);             /* 前 n-1 字节 ACK */
    }
    i2c_master_read_byte(cmd, data + len - 1, I2C_MASTER_NACK);          /* 末字节 NACK */
    i2c_master_stop(cmd);

    esp_err_t ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(1000));
    i2c_cmd_link_delete(cmd);
    i2c_bus_unlock();
    return ret;
}

/** 无寄存器地址的裸写（AHT20 命令字节 0xAC 0x33 0x00 等） */
esp_err_t HW_I2C_WriteRaw(uint8_t dev_addr, const uint8_t *data, size_t len)
{
    if (len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    i2c_bus_lock();
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write(cmd, (uint8_t *)data, len, true);
    i2c_master_stop(cmd);

    esp_err_t ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(1000));
    i2c_cmd_link_delete(cmd);
    i2c_bus_unlock();
    return ret;
}

/** 发送写地址，根据 ACK 判断从机是否在线 */
bool HW_I2C_ProbeDevice(uint8_t dev_addr)
{
    i2c_bus_lock();
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (dev_addr << 1) | I2C_MASTER_WRITE, true); /* 仅探测地址应答 */
    i2c_master_stop(cmd);

    esp_err_t ret = i2c_master_cmd_begin(HW_I2C_NUM, cmd, pdMS_TO_TICKS(100)); /* 短超时 */
    i2c_cmd_link_delete(cmd);
    i2c_bus_unlock();
    return (ret == ESP_OK);                    /* OK 表示收到 ACK，设备存在 */
}
