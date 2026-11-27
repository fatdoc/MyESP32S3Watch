/*
 * LCD 底层初始化（GPIO + SPI + 控制器寄存器序列）
 */
#include "../Inc/lcd_init.h"    /* 引脚宏、LCD_Init/LCD_WR_DATA 声明 */
#include <string.h>              /* memset 清零 spi_transaction_t */
#include <assert.h>               /* assert 校验 SPI 初始化返回值 */
#include <math.h>                 /* expf：亮度指数映射 */
#include "freertos/task.h"       /* vTaskDelay 复位、Sleep out 等待 */
#include "driver/ledc.h"         /* LEDC PWM 调背光 */
#include "nvs.h"                 /* 亮度持久化 */

/* 背光 PWM：蜂鸣器已占用 LEDC_TIMER_0/CHANNEL_0，这里用 TIMER_1/CHANNEL_1 */
#define BLK_LEDC_MODE      LEDC_LOW_SPEED_MODE
#define BLK_LEDC_TIMER     LEDC_TIMER_1
#define BLK_LEDC_CHANNEL   LEDC_CHANNEL_1
#define BLK_PWM_FREQ_HZ    20000          /* 20kHz，避开可听频段，屏幕不闪 */
#define BLK_RESOLUTION     LEDC_TIMER_8_BIT
#define BLK_DEFAULT_PCT    70             /* 默认亮度 70% */
#define BLK_NVS_NAMESPACE  "cfg"
#define BLK_NVS_KEY        "blk"

static uint8_t s_blk_pct = BLK_DEFAULT_PCT; /* 当前亮度百分比 */

spi_device_handle_t spi = NULL;  /* 全局 SPI 从设备句柄，供 LCD_WR_DATA 发送像素 */

static const spi_bus_config_t buscfg = {
	.miso_io_num = LCD_MISO_PIN,     /* 屏无 MISO 回读时设为 -1 */
	.mosi_io_num = LCD_MOSI_PIN,     /* 主机 MOSI 接屏 DIN */
	.sclk_io_num = LCD_SCK_PIN,      /* SPI 时钟 */
	.quadwp_io_num = -1,             /* 非 QSPI */
	.quadhd_io_num = -1,
	.max_transfer_sz = 65520,        /* 单次传输上限字节（略小于 64K） */
};

static const spi_device_interface_config_t devcfg = {
	.clock_speed_hz = SPI_MASTER_FREQ_80M, /* SPI 时钟 80MHz，花屏可降为 40M */
	.mode = 0,                       /* CPOL=0 CPHA=0 */
	.spics_io_num = LCD_CS_PIN,      /* 片选 GPIO */
	.queue_size = 7,                 /* 事务队列深度（本文件用 polling，仍占位） */
	.flags = SPI_DEVICE_HALFDUPLEX,  /* 半双工只发 */
};

/** 配置 RES/DC/BLK 为输出并注册 SPI 总线与从设备 */
static void LCD_GPIO_Init(void)
{
	esp_err_t ret;                   /* 各步返回码 */

	gpio_config_t io_conf = {
		.pin_bit_mask = ((1ULL << LCD_RES_PIN) | (1ULL << LCD_DC_PIN)),
		.intr_type = GPIO_INTR_DISABLE, /* 不用 GPIO 中断 */
		.mode = GPIO_MODE_OUTPUT,      /* 推挽输出 */
		.pull_down_en = GPIO_PULLDOWN_DISABLE,
		.pull_up_en = GPIO_PULLUP_DISABLE,
	};

	gpio_config(&io_conf);           /* 应用 GPIO 配置 */
	ret = spi_bus_initialize(LCD_SPI_PORT, &buscfg, SPI_DMA_CH_AUTO); /* 初始化 SPI2 总线，自动 DMA */
	assert(ret == ESP_OK);
	ret = spi_bus_add_device(LCD_SPI_PORT, &devcfg, &spi); /* 挂载 LCD 从设备 */
	assert(ret == ESP_OK);

	LCD_RES_Set();                   /* 复位脚默认高 */
	LCD_DC_Set();                    /* 数据/命令选择默认高（数据） */
	LCD_Backlight_Init();            /* IO14 交给 LEDC 输出 PWM，初始关灯 */
}

/* ---------------- 背光亮度（IO14 → S8050 → LEDK） ---------------- */
/** 百分比 → 8 位占空比：gamma 曲线（低亮度不至于黑屏），并设最低可见亮度 */
static uint8_t blk_pct_to_duty(uint8_t pct)
{
	if (pct == 0)
		return 0;
	if (pct > 100)
		pct = 100;

	float x = (float)pct / 100.0f;
	float out = 255.0f * powf(x, 1.8f);      /* 1.8 次方：低档更亮、整体更平滑 */
	if (out < 26.0f)
		out = 26.0f;                          /* 最低可见亮度，避免拖到最低档看不见 */
	if (out > 255.0f)
		out = 255.0f;
	return (uint8_t)out;
}

void LCD_Backlight_Init(void)
{
	ledc_timer_config_t timer_cfg = {
		.speed_mode      = BLK_LEDC_MODE,
		.duty_resolution = BLK_RESOLUTION,
		.timer_num       = BLK_LEDC_TIMER,
		.freq_hz         = BLK_PWM_FREQ_HZ,
		.clk_cfg         = LEDC_AUTO_CLK,
	};
	ledc_timer_config(&timer_cfg);

	ledc_channel_config_t ch_cfg = {
		.gpio_num   = LCD_BLK_PIN,
		.speed_mode = BLK_LEDC_MODE,
		.channel    = BLK_LEDC_CHANNEL,
		.intr_type  = LEDC_INTR_DISABLE,
		.timer_sel  = BLK_LEDC_TIMER,
		.duty       = 0,                                     /* 先关灯，避免开机白屏 */
		.hpoint     = 0,
	};
	ledc_channel_config(&ch_cfg);
}

void LCD_SetBrightness(uint8_t percent)
{
	if (percent > 100)
		percent = 100;
	s_blk_pct = percent;

	uint32_t duty = blk_pct_to_duty(percent);
	ledc_set_duty(BLK_LEDC_MODE, BLK_LEDC_CHANNEL, duty);
	ledc_update_duty(BLK_LEDC_MODE, BLK_LEDC_CHANNEL);
}

uint8_t LCD_GetBrightness(void)
{
	return s_blk_pct;
}

void LCD_Backlight_Load(void)
{
	uint8_t pct = BLK_DEFAULT_PCT;
	nvs_handle_t h;
	if (nvs_open(BLK_NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
		uint8_t v = 0;
		if (nvs_get_u8(h, BLK_NVS_KEY, &v) == ESP_OK && v <= 100)
			pct = v;
		nvs_close(h);
	}
	if (pct < 10)
		pct = 10;   /* 以前保存过很低的亮度，统一抬到可见档 */
	LCD_SetBrightness(pct);
}

void LCD_Backlight_Save(void)
{
	nvs_handle_t h;
	if (nvs_open(BLK_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK)
		return;
	nvs_set_u8(h, BLK_NVS_KEY, s_blk_pct);
	nvs_commit(h);
	nvs_close(h);
}

/** SPI 发送单字节（调用前 DC 已由上层设为命令或数据） */
static inline void LCD_Writ_Bus(uint8_t dat)
{
	esp_err_t ret;
	spi_transaction_t t;
	memset(&t, 0, sizeof(t));        /* 清零结构体 */
	t.length = 8;                    /* 8 个时钟位 */
	t.tx_buffer = &dat;              /* 发送缓冲区指针 */

	ret = spi_device_polling_transmit(spi, &t); /* 阻塞直到发完 */
	assert(ret == ESP_OK);
}

/** 写 8 位显示数据或命令参数 */
static inline void LCD_WR_DATA8(uint8_t dat)
{
	LCD_Writ_Bus(dat);               /* 与单字节总线写相同 */
}

/** 写 16 位 RGB565，高字节先出（与控制器 GRAM 序一致） */
inline void LCD_WR_DATA(uint16_t dat)
{
	esp_err_t ret;
	spi_transaction_t t;
	memset(&t, 0, sizeof(t));
	uint8_t tx_buf[2] = {
		(dat >> 8) & 0xFF,          /* 高字节 */
		dat & 0xFF                   /* 低字节 */
	};
	t.length = 16;                   /* 16 位 */
	t.tx_buffer = tx_buf;

	ret = spi_device_polling_transmit(spi, &t);
	assert(ret == ESP_OK);
}

/** DC 拉低发命令索引 1 字节，再拉高回数据模式 */
static inline void LCD_WR_REG(uint8_t dat)
{
	LCD_DC_Clr();                    /* 命令模式 */
	LCD_Writ_Bus(dat);               /* 命令码 */
	LCD_DC_Set();                    /* 恢复数据模式 */
}

/** 设置 GRAM 窗口并发送写 RAM 命令 0x2C；偏移与 USE_HORIZONTAL 及 FPC 走线有关 */
void LCD_Address_Set(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
	if (USE_HORIZONTAL == 0)         /* 竖屏方向 0 */
	{
		LCD_WR_REG(0x2a);            /* CASET 列地址 */
		LCD_WR_DATA(x1 );
		LCD_WR_DATA(x2 );
		LCD_WR_REG(0x2b);            /* RASET 行地址 */
		LCD_WR_DATA(y1 + 20);        /* Y 方向硬件偏移 20 */
		LCD_WR_DATA(y2 + 20);
		LCD_WR_REG(0x2c);            /* RAMWR 开始写像素 */
	}
	else if (USE_HORIZONTAL == 1)    /* 竖屏方向 1 */
	{
		LCD_WR_REG(0x2a);
		LCD_WR_DATA(x1);
		LCD_WR_DATA(x2);
		LCD_WR_REG(0x2b);
		LCD_WR_DATA(y1 + 80);        /* 另一组 Y 偏移 */
		LCD_WR_DATA(y2 + 80);
		LCD_WR_REG(0x2c);
	}
	else if (USE_HORIZONTAL == 2)    /* 横屏 2 */
	{
		LCD_WR_REG(0x2a);
		LCD_WR_DATA(x1);
		LCD_WR_DATA(x2);
		LCD_WR_REG(0x2b);
		LCD_WR_DATA(y1);             /* 无额外偏移 */
		LCD_WR_DATA(y2);
		LCD_WR_REG(0x2c);
	}
	else                             /* 横屏 3 */
	{
		LCD_WR_REG(0x2a);
		LCD_WR_DATA(x1 + 80);        /* X 方向偏移 */
		LCD_WR_DATA(x2 + 80);
		LCD_WR_REG(0x2b);
		LCD_WR_DATA(y1);
		LCD_WR_DATA(y2);
		LCD_WR_REG(0x2c);
	}
}

/** 硬件复位 + ST7789 寄存器序列 + 开显示 */
void LCD_Init(void)
{
	LCD_GPIO_Init();                 /* SPI 与 GPIO */

	LCD_RES_Clr();                   /* 复位拉低 */
	vTaskDelay(pdMS_TO_TICKS(100)); /* 保持低电平 */
	LCD_RES_Set();                   /* 释放复位 */
	vTaskDelay(pdMS_TO_TICKS(100)); /* 等待控制器启动 */

	LCD_WR_REG(0x11);                /* Sleep Out */
	vTaskDelay(pdMS_TO_TICKS(120)); /*  datasheet 要求等待 */

	LCD_WR_REG(0x36);                /* MADCTL 显示方向/扫描 */
	if (USE_HORIZONTAL == 0)
		LCD_WR_DATA8(0x00);
	else if (USE_HORIZONTAL == 1)
		LCD_WR_DATA8(0xC0);
	else if (USE_HORIZONTAL == 2)
		LCD_WR_DATA8(0x70);
	else
		LCD_WR_DATA8(0xA0);

	LCD_WR_REG(0x3A);                /* COLMOD 像素格式 */
	LCD_WR_DATA8(0x05);              /* 16bit/pixel */

	LCD_WR_REG(0xB2);                /* Porch 设置 */
	LCD_WR_DATA8(0x0C);
	LCD_WR_DATA8(0x0C);
	LCD_WR_DATA8(0x00);
	LCD_WR_DATA8(0x33);
	LCD_WR_DATA8(0x33);

	LCD_WR_REG(0xB7);                /* Gate Control */
	LCD_WR_DATA8(0x35);

	LCD_WR_REG(0xBB);                /* VCOM */
	LCD_WR_DATA8(0x32);

	LCD_WR_REG(0xC2);                /* VRH 等 */
	LCD_WR_DATA8(0x01);

	LCD_WR_REG(0xC3);                /* VRH */
	LCD_WR_DATA8(0x15);

	LCD_WR_REG(0xC4);                /* VDV */
	LCD_WR_DATA8(0x20);

	LCD_WR_REG(0xC6);                /* Frame Rate */
	LCD_WR_DATA8(0x0F);              /* 约 60Hz */

	LCD_WR_REG(0xD0);                /* Power Control */
	LCD_WR_DATA8(0xA4);
	LCD_WR_DATA8(0xA1);

	/* 正伽马 14 参数 */
	LCD_WR_REG(0xE0);
	LCD_WR_DATA8(0xD0);
	LCD_WR_DATA8(0x08);
	LCD_WR_DATA8(0x0E);
	LCD_WR_DATA8(0x09);
	LCD_WR_DATA8(0x09);
	LCD_WR_DATA8(0x05);
	LCD_WR_DATA8(0x31);
	LCD_WR_DATA8(0x33);
	LCD_WR_DATA8(0x48);
	LCD_WR_DATA8(0x17);
	LCD_WR_DATA8(0x14);
	LCD_WR_DATA8(0x15);
	LCD_WR_DATA8(0x31);
	LCD_WR_DATA8(0x34);

	/* 负伽马 14 参数 */
	LCD_WR_REG(0xE1);
	LCD_WR_DATA8(0xD0);
	LCD_WR_DATA8(0x08);
	LCD_WR_DATA8(0x0E);
	LCD_WR_DATA8(0x09);
	LCD_WR_DATA8(0x09);
	LCD_WR_DATA8(0x15);
	LCD_WR_DATA8(0x31);
	LCD_WR_DATA8(0x33);
	LCD_WR_DATA8(0x48);
	LCD_WR_DATA8(0x17);
	LCD_WR_DATA8(0x14);
	LCD_WR_DATA8(0x15);
	LCD_WR_DATA8(0x31);
	LCD_WR_DATA8(0x34);
	LCD_WR_REG(0x21);                /* Display Inversion On */

	LCD_WR_REG(0x29);                /* Display On */
}

/* 运行期切显示方向：MADCTL(0x36)。竖屏 0x00；横屏 0x60（MV|MX）或 0xA0（MV|MY），
 * 两者镜像方向相反，画面上下颠倒就换另一个。小电视横屏播放时用，退出再切回来。 */
void LCD_SetRotation(uint8_t madctl)
{
	LCD_WR_REG(0x36);
	LCD_WR_DATA8(madctl);
}

/* ---------------- 面板休眠（低功耗模式用） ---------------- */
/* 背光关掉之后，ST7789 的控制逻辑和 GRAM 刷新还在吃 2~4mA。
 * 发 0x28(Display Off) + 0x10(Sleep In) 可以把它压到几十 µA。
 * 代价：Sleep In 期间 GRAM 内容不保证保留，唤醒后必须整屏重绘，
 * 所以 LCD_DisplaySleep(false) 之后调用方要主动 invalidate 一次界面。 */
static bool s_panel_asleep;

bool LCD_PanelIsAsleep(void)
{
	return s_panel_asleep;
}

void LCD_DisplaySleep(bool sleep)
{
	if (sleep == s_panel_asleep)
		return;

	if (sleep) {
		LCD_WR_REG(0x28);                        /* Display Off：先关显示，再进深睡 */
		vTaskDelay(pdMS_TO_TICKS(10));
		LCD_WR_REG(0x10);                        /* Sleep In */
		s_panel_asleep = true;
	} else {
		LCD_WR_REG(0x11);                        /* Sleep Out */
		vTaskDelay(pdMS_TO_TICKS(120));          /* datasheet 要求等 120ms 才能发后续命令 */
		LCD_WR_REG(0x29);                        /* Display On */
		s_panel_asleep = false;
	}
}
