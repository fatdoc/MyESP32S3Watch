/*
 * MPU6050 驱动与计步（硬件 I2C）。
 * - 读数：单读加速度/陀螺或 14 字节 burst（与 ReadAll 对齐）。
 * - 计步：|a| 高通峰值 + 陀螺高通门控 + 短时 |a| 极差静止判定；详见下方 STEP_* 宏与 AI_Read.md。
 */
#include "Inc/mpu6050.h"        /* 寄存器与数据结构 */
#include "Inc/hw_i2c.h"         /* 总线读写 */
#include "freertos/FreeRTOS.h"  /* TickType_t */
#include "freertos/task.h"      /* xTaskGetTickCount、vTaskDelay */
#include "esp_log.h"            /* 初始化日志 */
#include <stdbool.h>            /* bool / 计步状态机 */
#include <math.h>               /* sqrtf */

static const char *TAG = "MPU6050";
static bool s_mpu_ready = false;
static uint8_t s_mpu_addr = MPU6050_ADDR;   /* 探测到的实际 7 位地址 */

/* WHO_AM_I 合法值：MPU6050/MPU6500/MPU9250 及其兼容型号 */
static bool mpu_id_supported(uint8_t id)
{
    switch (id) {
    case 0x68:   /* MPU6050 */
    case 0x69:   /* AD0=1 的 MPU6050 */
    case 0x70:   /* MPU6500 */
    case 0x71:   /* MPU6500/MPU9250 变体 */
    case 0x73:   /* MPU9250 */
    case 0x98:   /* MPU6555 / ICM 兼容 */
        return true;
    default:
        return false;
    }
}

/** 唤醒 MPU6050 并配置采样率、DLPF、陀螺/加速度满量程 */
/*
 * 上电配置（Invensense 寄存器语义，具体位域见芯片手册）：
 * - SMPLRT_DIV：降低输出速率，减轻 I2C 与主循环压力。
 * - CONFIG：DLPF，影响陀螺/加速度有效带宽。
 * - GYRO_CONFIG 0x18：±2000°/s，计步里 gyro_hp 按该量程理解 LSB。
 * - ACCEL_CONFIG 0x01：加速度满量程，与 STEP_MAG_CLAMP、峰值门限的工程假设一致；换量程需重标定 STEP_*。
 */
void MPU6050_Init(void)
{
    ESP_LOGI(TAG, "MPU6050 初始化开始...");
    s_mpu_ready = false;
    s_mpu_addr = MPU6050_ADDR;

    /* AD0 接地是 0x68，接高电平是 0x69；两个地址都探一次，兼容不同模块 */
    uint8_t found_addr = 0;
    for (int i = 0; i < 2; i++) {
        uint8_t addr = (i == 0) ? MPU6050_ADDR : MPU6050_ADDR_ALT;
        uint8_t id = 0;
        bool ack = HW_I2C_ProbeDevice(addr);
        esp_err_t ret = ack ? HW_I2C_ReadReg(addr, MPU6050_WHO_AM_I, &id) : ESP_FAIL;
        ESP_LOGI(TAG, "addr 0x%02X probe=%s WHO_AM_I=0x%02X", addr, ack ? "ACK" : "NOACK", id);
        if (ack && ret == ESP_OK && mpu_id_supported(id)) {
            found_addr = addr;
            break;
        }
    }

    if (found_addr == 0) {
        /* 没探测到就不写配置、不置就绪：上层读数返回 0，避免把总线垃圾当成姿态数据 */
        ESP_LOGE(TAG, "未检测到 MPU6050（0x68/0x69 均无有效 WHO_AM_I）");
        ESP_LOGE(TAG, "检查：VCC=3V3、GND、SDA=IO5、SCL=IO4，AD0 接地=0x68 / 接高=0x69");
        return;
    }

    s_mpu_addr = found_addr;
    ESP_LOGI(TAG, "使用地址 0x%02X", s_mpu_addr);

    HW_I2C_WriteReg(s_mpu_addr, MPU6050_PWR_MGMT_1, 0x00); /* 退出睡眠 */
    vTaskDelay(pdMS_TO_TICKS(100));                         /* 等振荡与电源稳定 */

    HW_I2C_WriteReg(s_mpu_addr, MPU6050_SMPLRT_DIV, 0x07);
    HW_I2C_WriteReg(s_mpu_addr, MPU6050_CONFIG, 0x06);
    HW_I2C_WriteReg(s_mpu_addr, MPU6050_GYRO_CONFIG, 0x18);
    HW_I2C_WriteReg(s_mpu_addr, MPU6050_ACCEL_CONFIG, 0x01);

    ESP_LOGI(TAG, "MPU6050 初始化完成");
    s_mpu_ready = true;
}

bool MPU6050_IsReady(void)
{
    return s_mpu_ready;
}

/** 读加速度计 XYZ 原始值（16 位）；未就绪或总线失败时输出 0 */
void MPU6050_ReadAccel(int16_t *ax, int16_t *ay, int16_t *az)
{
    if (!s_mpu_ready) {
        *ax = 0; *ay = 0; *az = 0;
        return;
    }
    uint8_t buf[6] = { 0 };
    if (HW_I2C_ReadRegs(s_mpu_addr, MPU6050_ACCEL_XOUT_H, buf, 6) != ESP_OK) {
        *ax = 0; *ay = 0; *az = 0;
        return;
    }
    /* 大端有符号 16 位：高字节在前 */
    *ax = (int16_t)((buf[0] << 8) | buf[1]);
    *ay = (int16_t)((buf[2] << 8) | buf[3]);
    *az = (int16_t)((buf[4] << 8) | buf[5]);
}

/** 读陀螺仪 XYZ 原始值；未就绪或总线失败时输出 0 */
void MPU6050_ReadGyro(int16_t *gx, int16_t *gy, int16_t *gz)
{
    if (!s_mpu_ready) {
        *gx = 0; *gy = 0; *gz = 0;
        return;
    }
    uint8_t buf[6] = { 0 };
    if (HW_I2C_ReadRegs(s_mpu_addr, MPU6050_GYRO_XOUT_H, buf, 6) != ESP_OK) {
        *gx = 0; *gy = 0; *gz = 0;
        return;
    }

    *gx = (int16_t)((buf[0] << 8) | buf[1]);
    *gy = (int16_t)((buf[2] << 8) | buf[3]);
    *gz = (int16_t)((buf[4] << 8) | buf[5]);
}

/** 读 WHO_AM_I 寄存器；未就绪返回 0 */
uint8_t MPU6050_GetID(void)
{
    if (!s_mpu_ready) {
        return 0;
    }
    uint8_t who_am_i = 0;
    HW_I2C_ReadReg(s_mpu_addr, MPU6050_WHO_AM_I, &who_am_i);
    return who_am_i;
}

/**  burst 读 14 字节：加速度、温度、陀螺仪；失败时全部置 0 */
void MPU6050_ReadAll(MPU6050_Data *data)
{
    if (data == NULL) return; /* 避免空指针解引用 */

    data->ax = 0; data->ay = 0; data->az = 0;
    data->temp = 0.0f;
    data->gx = 0; data->gy = 0; data->gz = 0;
    if (!s_mpu_ready) {
        return;
    }

    uint8_t buf[14] = { 0 };
    if (HW_I2C_ReadRegs(s_mpu_addr, MPU6050_ACCEL_XOUT_H, buf, sizeof(buf)) != ESP_OK) {
        return;
    }

    data->ax = (int16_t)((buf[0] << 8) | buf[1]);
    data->ay = (int16_t)((buf[2] << 8) | buf[3]);
    data->az = (int16_t)((buf[4] << 8) | buf[5]);

    int16_t traw = (int16_t)((buf[6] << 8) | buf[7]);
    data->temp = ((float)traw / 340.0f) + 36.53f;

    data->gx = (int16_t)((buf[8] << 8) | buf[9]);
    data->gy = (int16_t)((buf[10] << 8) | buf[11]);
    data->gz = (int16_t)((buf[12] << 8) | buf[13]);
}

/*
 * 计步：加速度 |a| 高通峰值 + 陀螺 (ω−EMA_ω) 模长门控 + |a| 短时极差静止窗。
 * 调参速查（宏定义都在本文件内）：
 *   静置误加 → 提 PEAK / GYRO_HP_MIN / IDLE_MAG_SPAN
 *   走路漏计 → 降 PEAK / GYRO_HP_MIN，或略提 DISARM、略减 REARM_TIMEOUT（慎）
 */
#define STEP_MAG_EMA_ALPHA   0.88f   /* |a| 低通；大则 hp 更钝、误计减但易漏软步 */
#define STEP_HP_ARM_THRESH   620.f   /* 上一拍 hp 须低于此，抑制连续高位触发（原 360，摇快时 hp 下不来会挡触发） */
#define STEP_HP_PEAK_THRESH  780.f   /* 当前 hp 须超此才算一步冲击 */
#define STEP_MIN_INTERVAL_MS 420      /* 两步最小间隔 */
#define STEP_WARMUP_MS       800      /* 上电后仅建 EMA、不计步 */
#define STEP_MAG_CLAMP_LO    3000.f   /* 模长钳位，避免异常读数冻住 EMA */
#define STEP_MAG_CLAMP_HI    24000.f
#define STEP_GYRO_HP_MIN     95.f     /* 陀螺高通模长下限；非原始 |ω| */
#define STEP_HP_DISARM       140.f    /* hp 低至此以下才再次允许触发（原 85，连续摇动时 hp 落不到 85 会锁死武装） */
#define STEP_REARM_TIMEOUT_MS 480     /* hp 长期不降时强制武装，防快跑卡死（原 780，缩短让快摇能重新武装） */
#define STEP_IDLE_MAG_SPAN   320.f    /* max(|a|)−min(|a|) 在窗口内小于此 → 静止 */
#define STEP_IDLE_HIST_LEN   16       /* 静止窗采样个数，× 主循环周期 ≈ 窗长 */
/* 二次确认：检测到峰值后，需要在窗口期内“回落”才算一步，抑制手持摇晃的孤立尖峰 */
#define STEP_CONFIRM_WINDOW_MS   240
#define STEP_CONFIRM_FALL_THRESH 140.f
/* 步行模式：需要在窗口内出现连续步态才开始计数，避免“拿起晃一下”产生孤立 1 步 */
#define STEP_WALK_PAIR_WINDOW_MS  2000
#define STEP_WALK_EXIT_IDLE_MS    5000

/** 计步用：一次 I2C 事务取加速度+陀螺，时间对齐 */
static void mpu6050_read_accel_gyro_burst(int16_t *ax, int16_t *ay, int16_t *az,
                                            int16_t *gx, int16_t *gy, int16_t *gz)
{
    uint8_t buf[14] = { 0 };
    HW_I2C_ReadRegs(s_mpu_addr, MPU6050_ACCEL_XOUT_H, buf, sizeof(buf));
    *ax = (int16_t)((buf[0] << 8) | buf[1]);
    *ay = (int16_t)((buf[2] << 8) | buf[3]);
    *az = (int16_t)((buf[4] << 8) | buf[5]);
    *gx = (int16_t)((buf[8] << 8) | buf[9]);
    *gy = (int16_t)((buf[10] << 8) | buf[11]);
    *gz = (int16_t)((buf[12] << 8) | buf[13]);
}

/** 返回累计步数；内部静态状态，周期性调用以更新检测 */
uint32_t MPU6050_GetSteps(void)
{
    if (!s_mpu_ready) {
        return 0;
    }
    static uint32_t step_count = 0;   /* 累计步数（上电清零；跨天逻辑若需要可在 health 层做） */
    static int16_t last_raw_ax = 0, last_raw_ay = 0, last_raw_az = 0;
    static uint8_t stuck_cnt = 0;     /* 连续相同加速度读数计数，用于 was_stuck 抑制假沿 */
    static uint32_t last_step_time = 0; /* tick，用于 MIN_INTERVAL 与 REARM_TIMEOUT */
    static float ema_mag = 0.f;         /* |a| 慢跟踪，形成高通 hp=mag-ema */
    static float ema_gx = 0.f, ema_gy = 0.f, ema_gz = 0.f; /* 陀螺逐轴慢跟踪，去零偏 */
    static float last_hp = 0.f;       /* 上一拍 hp，判上升沿 */
    static bool first = true;
    static uint32_t first_tick = 0;
    static bool hp_armed = true;        /* 计步后关闭，DISARM 或超时后再开 */
    static bool pending = false;        /* 峰值已出现，等待回落确认 */
    static uint32_t pending_tick = 0;
    static bool walk_mode = false;      /* 已识别为“连续步行” */
    static bool first_candidate = false;/* 非 walk_mode 下的第一步候选（不立刻计数） */
    static uint32_t first_candidate_tick = 0;
    static float mag_hist[STEP_IDLE_HIST_LEN]; /* 最近 |a|，算极差判 idle_mag */
    static uint8_t mag_hist_i = 0;
    static uint8_t mag_hist_n = 0;

    int16_t ax, ay, az, gx, gy, gz;
    mpu6050_read_accel_gyro_burst(&ax, &ay, &az, &gx, &gy, &gz);

    /* 与上一帧加速度完全相同：多为 I2C 重读或器件未更新；累加 stuck_cnt，本帧不参与计步 */
    if (ax == last_raw_ax && ay == last_raw_ay && az == last_raw_az) {
        if (stuck_cnt < 255) stuck_cnt++;
        last_raw_ax = ax; last_raw_ay = ay; last_raw_az = az;
        return step_count;
    }
    /* 刚结束“连续重复读”时 was_stuck=1，用来抑制紧接着的假上升沿 */
    uint8_t was_stuck = (stuck_cnt >= 3) ? 1u : 0u;
    stuck_cnt = 0;
    last_raw_ax = ax; last_raw_ay = ay; last_raw_az = az;

    int32_t mag_sq = (int32_t)ax * ax + (int32_t)ay * ay + (int32_t)az * az;
    float mag = sqrtf((float)mag_sq);
    /* 钳位后再参与 EMA：极端值不拖垮慢跟踪，也避免 sqrt/后续比较异常 */
    if (mag < STEP_MAG_CLAMP_LO) {
        mag = STEP_MAG_CLAMP_LO;
    } else if (mag > STEP_MAG_CLAMP_HI) {
        mag = STEP_MAG_CLAMP_HI;
    }

    uint32_t now = xTaskGetTickCount();
    /* 首帧：只种子 EMA，不产生 hp 事件，避免上电瞬间误计 */
    if (first) {
        ema_mag = mag;
        ema_gx = (float)gx;
        ema_gy = (float)gy;
        ema_gz = (float)gz;
        last_hp = 0.f;
        first_tick = now;
        first = false;
        return step_count;
    }

    /* 高通近似：当前模长相对“局部均值”的偏离；先算 hp 再用新 mag 更新 ema（标准 EMA 高通写法） */
    float hp = mag - ema_mag;
    ema_mag = STEP_MAG_EMA_ALPHA * ema_mag + (1.f - STEP_MAG_EMA_ALPHA) * mag;

    /* 陀螺同理：gxp 等为角速度相对慢基准的变化，模长作“是否有转腕”门控 */
    float gxp = (float)gx - ema_gx;
    float gyp = (float)gy - ema_gy;
    float gzp = (float)gz - ema_gz;
    float gyro_hp_mag = sqrtf(gxp * gxp + gyp * gyp + gzp * gzp);
    ema_gx = STEP_MAG_EMA_ALPHA * ema_gx + (1.f - STEP_MAG_EMA_ALPHA) * (float)gx;
    ema_gy = STEP_MAG_EMA_ALPHA * ema_gy + (1.f - STEP_MAG_EMA_ALPHA) * (float)gy;
    ema_gz = STEP_MAG_EMA_ALPHA * ema_gz + (1.f - STEP_MAG_EMA_ALPHA) * (float)gz;

    /* 预热期：持续更新 EMA/陀螺基准，但不判 strike，避免冷启动抖动 */
    if ((int32_t)(now - first_tick) < pdMS_TO_TICKS(STEP_WARMUP_MS)) {
        last_hp = hp;
        return step_count;
    }

    /* 环形缓冲记录最近 |a|，用于判断“长时间几乎不动”→ idle，屏蔽纹波尖峰 */
    mag_hist[mag_hist_i] = mag;
    mag_hist_i = (uint8_t)((mag_hist_i + 1) % STEP_IDLE_HIST_LEN);
    if (mag_hist_n < STEP_IDLE_HIST_LEN) {
        mag_hist_n++;
    }

    bool idle_mag = false;
    if (mag_hist_n >= STEP_IDLE_HIST_LEN) {
        float mn = mag_hist[0], mx = mag_hist[0];
        for (int i = 1; i < STEP_IDLE_HIST_LEN; i++) {
            if (mag_hist[i] < mn) {
                mn = mag_hist[i];
            }
            if (mag_hist[i] > mx) {
                mx = mag_hist[i];
            }
        }
        /* 极差过小：整段窗口内加速度模长几乎不变，视为静置，不允许计步 */
        idle_mag = (mx - mn) < STEP_IDLE_MAG_SPAN;
    }

    /* 长时间无步态：退出 walk_mode，下一次需重新“成对确认” */
    if (walk_mode && (int32_t)(now - last_step_time) > pdMS_TO_TICKS(STEP_WALK_EXIT_IDLE_MS)) {
        walk_mode = false;
        first_candidate = false;
    }

    /* 待确认：窗口内回落到较低 hp 才计步；超时则丢弃该次峰值 */
    if (pending) {
        if ((int32_t)(now - pending_tick) > pdMS_TO_TICKS(STEP_CONFIRM_WINDOW_MS)) {
            pending = false;
        } else if (!idle_mag && hp < STEP_CONFIRM_FALL_THRESH &&
                   (now - last_step_time) > pdMS_TO_TICKS(STEP_MIN_INTERVAL_MS)) {
            if (!walk_mode) {
                /* 非步行模式：第一步先当候选，不直接计数 */
                if (!first_candidate) {
                    first_candidate = true;
                    first_candidate_tick = now;
                    last_step_time = now; /* 仍用于间隔门限，避免候选期间重复触发 */
                } else {
                    /* 第二步在窗口内到来：补记 2 步并进入步行模式 */
                    if ((int32_t)(now - first_candidate_tick) <= pdMS_TO_TICKS(STEP_WALK_PAIR_WINDOW_MS)) {
                        step_count += 2;
                        walk_mode = true;
                    }
                    first_candidate = false;
                    last_step_time = now;
                }
            } else {
                /* 已在步行模式：正常 +1 */
                step_count++;
                last_step_time = now;
            }
            hp_armed = false;
            pending = false;
        }
    }

    /* 重新武装：高通已回落（冲击结束）或超时兜底（快跑时 hp 可能来不及落到 DISARM 以下） */
    if (hp < STEP_HP_DISARM ||
        (int32_t)(now - last_step_time) > pdMS_TO_TICKS(STEP_REARM_TIMEOUT_MS)) {
        hp_armed = true;
    }

    /* strike：已武装 + 非静置 + 非刚脱离 stuck + 加速度上升沿 + 陀螺有足够摆动 */
    int strike = (hp_armed && !idle_mag && !was_stuck && last_hp < STEP_HP_ARM_THRESH &&
                  hp > STEP_HP_PEAK_THRESH && gyro_hp_mag >= STEP_GYRO_HP_MIN);
    /* 检测到峰值：进入待确认（需要回落才 +1），抑制手持甩动的孤立尖峰 */
    if (strike) {
        pending = true;
        pending_tick = now;
    }
    /* 本帧 hp 留给下一帧当 last_hp，形成“上一拍低、本拍高”的边沿检测 */
    last_hp = hp;

    /* 调试：每秒打一次关键状态，确认“摇不动”是 hp 下不来锁武装、还是 gyro 门控挡住。
     * 定版后注释掉这 4 行即可（约 1Hz，不影响性能）。 */
    {
        static uint32_t dbg_tick = 0;
        if ((int32_t)(now - dbg_tick) > pdMS_TO_TICKS(1000)) {
            dbg_tick = now;
            ESP_LOGI("STEPDBG", "hp=%d armed=%d idle=%d gyro_hp=%d steps=%lu",
                     (int)hp, (int)hp_armed, (int)idle_mag, (int)gyro_hp_mag,
                     (unsigned long)step_count);
        }
    }
    return step_count;
}

/* ---------------- 夜间监视模式（睡眠低功耗） ---------------- */
/* 判"有没有翻身"只需要重力方向，也就是加速度计；陀螺仪在 3.9mA 里占大头（约 2.7mA）。
 * PWR_MGMT_2 低三位分别是 STBY_XG / STBY_YG / STBY_ZG，置 1 即让陀螺三轴待机；
 * 同时把采样率从 125Hz 降到 20Hz（1kHz / (1+49)），判姿态完全够用。
 * 退出时恢复 125Hz 全开：计步算法要用陀螺仪做门控（mpu6050.c 的 gyro_hp）。 */
void MPU6050_SetMonitorMode(bool on)
{
    if (!s_mpu_ready)
        return;

    if (on) {
        HW_I2C_WriteReg(s_mpu_addr, MPU6050_PWR_MGMT_2, 0x07); /* 陀螺 XYZ 待机 */
        HW_I2C_WriteReg(s_mpu_addr, MPU6050_SMPLRT_DIV, 49);   /* 20Hz */
    } else {
        HW_I2C_WriteReg(s_mpu_addr, MPU6050_PWR_MGMT_2, 0x00); /* 陀螺恢复工作 */
        HW_I2C_WriteReg(s_mpu_addr, MPU6050_SMPLRT_DIV, 0x07); /* 回 125Hz */
    }
}
