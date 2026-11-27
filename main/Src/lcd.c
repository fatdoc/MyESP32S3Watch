/*
 * LCD 图形/文字绘制实现
 *
 * 提供能力：
 * - 基础绘图：点、线、矩形、圆、圆角矩形、区域填充
 * - 文本渲染：ASCII 与中文点阵字库显示
 * - 图片与测试图案：图片显示、色条/灰阶调试
 *
 * 逐行注释：除字库索引循环等纯机械递增行外，主要语句行尾或上一行均有中文说明；
 * 若需对某一函数做到「字面每一行」展开，可指定函数名再补。
 */
#include "Inc/lcd.h"              /* LCD 对外接口与屏参 */
#include "Inc/lcd_init.h"         /* 地址窗口、DC、SPI 写数据等底层 */
#include "Inc/lcdfont.h"          /* 中英文字模数据 */
#include "driver/spi_master.h"    /* ESP-IDF SPI 主机轮询发送 */
#include <stdlib.h>               /* malloc/free */
#include <stdint.h>               /* 定宽整数类型 */
#include <string.h>               /* memset、memcmp、strlen */

#define MAX_BUFFER_SIZE 256       /* SPI 聚合发送缓冲上限（uint16 个数） */

/** 矩形区域 RGB565 填充（分块 SPI 发送） */
void LCD_Fill(uint16_t xsta, uint16_t ysta, uint16_t xend, uint16_t yend, uint16_t color)
{
	/* 面板处于 Sleep In 状态时不要发数据：ST7789 睡眠中只接受极少数命令，
	 * 强行写 GRAM 既无效又白耗 SPI 时间。 */
	if (LCD_PanelIsAsleep())
		return;

	esp_err_t ret;                 /* SPI 事务返回值 */
	spi_transaction_t t;         /* SPI 传输描述 */
	memset(&t, 0, sizeof(t));     /* 清零事务结构 */

	uint32_t pixelCount = (xend - xsta + 1) * (yend - ysta + 1); /* 矩形内总像素数 */
	uint16_t color_buf = (uint16_t)((color << 8) | (color >> 8)); /* RGB565 字节序与 SPI 一致 */

	LCD_Address_Set(xsta, ysta, xend, yend); /* 设置 GRAM 窗口 */
	LCD_DC_Set();                            /* 切到数据模式 */

	uint16_t *buffer = (uint16_t *)malloc(MAX_BUFFER_SIZE * sizeof(uint16_t)); /* 块缓冲 */

	uint32_t remaining = pixelCount; /* 剩余待发像素数 */
	for (uint32_t i = 0; i < MAX_BUFFER_SIZE; i++) /* 预填一块同色 */
	{
		buffer[i] = color_buf;
	}

	t.tx_buffer = buffer;          /* 指向块缓冲 */

	while (remaining > 0)          /* 分块轮询发送直到发完 */
	{
		uint32_t chunk_size = (remaining > MAX_BUFFER_SIZE) ? MAX_BUFFER_SIZE : remaining; /* 本块大小 */
		t.length = chunk_size * sizeof(uint16_t) * 8; /* 位数 */
		ret = spi_device_polling_transmit(spi, &t); /* 轮询发送本块 */
		assert(ret == ESP_OK);     /* 发送必须成功 */
		remaining -= chunk_size;   /* 本块已发，扣减剩余 */
	}

	free(buffer);                  /* 释放块缓冲 */
}

/** 单像素写入 */
void LCD_DrawPoint(uint16_t x, uint16_t y, uint16_t color)
{
	LCD_Address_Set(x, y, x, y); /* 单点窗口 */
	LCD_WR_DATA(color);          /* 写该点颜色 */
}

/** 字库索引串与 s 前缀是否一致 */
static int glyph_index_match(const unsigned char *index, const uint8_t *s)
{
	size_t index_len = strlen((const char *)index); /* 索引串长度 */
	return (index_len > 0) && (memcmp(index, s, index_len) == 0); /* 非空且前缀一致 */
}

/** 24×24 点阵中文（tfont24） */
void LCD_ShowChinese24x24(uint16_t x, uint16_t y, uint8_t *s, uint16_t fc, uint16_t bc, uint8_t sizey, uint8_t mode)
{
	uint8_t i, j, m = 0;         /* 同 12×12 */
	uint16_t k;                  /* 字库下标 */
	uint16_t HZnum;              /* 字数 */
	uint16_t TypefaceNum;        /* 掩膜字节数 */
	uint16_t x0 = x;             /* 行起始列 */
	TypefaceNum = (sizey / 8 + ((sizey % 8) ? 1 : 0)) * sizey; /* 按高度折算 */
	HZnum = sizeof(tfont24) / sizeof(typFNT_GB24); /* 24×24 条目数 */
	for (k = 0; k < HZnum; k++)  /* 线性查表（同 16×16） */
	{
		if (glyph_index_match(tfont24[k].Index, s)) /* 索引匹配 */
		{
			LCD_Address_Set(x, y, x + sizey - 1, y + sizey - 1); /* 字窗口 */
			for (i = 0; i < TypefaceNum; i++) /* 逐掩膜字节 */
			{
				for (j = 0; j < 8; j++) /* 逐位 */
				{
					if (!mode)       /* 同 12×12：mode0 连续写，mode1 逐点 */
					{
						if (tfont24[k].Msk[i] & (0x01 << j))
							LCD_WR_DATA(fc);
						else
							LCD_WR_DATA(bc);
						m++;
						if (m % sizey == 0)
						{
							m = 0;
							break;
						}
					}
					else
					{
						if (tfont24[k].Msk[i] & (0x01 << j))
							LCD_DrawPoint(x, y, fc);
						x++;
						if ((x - x0) == sizey)
						{
							x = x0;
							y++;
							break;
						}
					}
				}
			}
		}
		continue;                  /* 未匹配继续扫表 */
	}
}

/** RGB565 原始像素流，length×width */
void LCD_ShowPicture(uint16_t x, uint16_t y, uint16_t length, uint16_t width, const uint8_t pic[])
{
	esp_err_t ret;                 /* SPI 返回值 */
	spi_transaction_t t;         /* SPI 事务描述 */
	memset(&t, 0, sizeof(t));      /* 初始化 SPI 事务 */
	/* CASET/RASET 与 LCD_Fill 相同：x2/y2 为包含端点；多 1 列/行会导致行尾换列错位，图像呈对角扭曲 */
	if (length == 0 || width == 0) {
		return;
	}
	uint16_t x_end = (uint16_t)(x + length - 1U);
	uint16_t y_end = (uint16_t)(y + width - 1U);
	LCD_Address_Set(x, y, x_end, y_end); /* 设置图片区域 GRAM 窗口 */
	uint32_t pixelCount = length * width; /* 总像素 */
	uint32_t dataSize = pixelCount * 2;   /* RGB565 每像素 2 字节 */
	uint32_t remaining = dataSize;        /* 剩余待发送字节 */
	uint32_t offset = 0;         /* pic 内偏移 */

	LCD_DC_Set();                /* 数据模式 */
	while (remaining > 0)        /* 分块轮询发 RGB565 原始流 */
	{
		uint32_t chunkSize = (remaining > MAX_BUFFER_SIZE) ? MAX_BUFFER_SIZE : remaining; /* 本块字节数 */
		t.length = chunkSize * 8; /* 发送位数 */

		t.tx_buffer = pic + offset; /* 当前块数据源指针 */
		ret = spi_device_polling_transmit(spi, &t); /* 轮询发送本块 */
		assert(ret == ESP_OK);     /* 发送必须成功 */

		offset += chunkSize;       /* 源偏移前进 */
		remaining -= chunkSize;    /* 剩余字节减少 */
	}
}

/** LVGL blit：大块 SPI 减少事务次数（原 512 像素/次 → 整带更快） */
#ifndef LCD_BLIT_PIXELS_CHUNK
#define LCD_BLIT_PIXELS_CHUNK 4096 /* 单次事务最大像素数（静态缓冲大小相关） */
#endif

/** LVGL：像素按 uint16 小端存，SPI 需高字节先发（与 LCD_WR_DATA 一致） */
void LCD_BlitRGB565(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, const uint16_t *src)
{
	/* 面板休眠中直接丢弃（见 LCD_DisplaySleep） */
	if (LCD_PanelIsAsleep())
		return;

	esp_err_t ret;                 /* SPI 返回值 */
	spi_transaction_t t;         /* SPI 事务描述 */
	memset(&t, 0, sizeof(t));     /* 清零事务 */
	LCD_Address_Set(x1, y1, x2, y2); /* 目标矩形窗口 */
	LCD_DC_Set();                /* 数据模式 */
	uint32_t total = (uint32_t)(x2 - x1 + 1) * (uint32_t)(y2 - y1 + 1); /* 总像素 */
	uint32_t idx = 0;            /* src 中已处理偏移 */
	static uint16_t swap_chunk[LCD_BLIT_PIXELS_CHUNK]; /* 字节序转换暂存 */
	while (idx < total) {          /* 按批转换字节序并发送 */
		uint32_t n = total - idx; /* 本批像素数 */
		if (n > LCD_BLIT_PIXELS_CHUNK) /* 不超过静态缓冲容量 */
			n = LCD_BLIT_PIXELS_CHUNK;
		for (uint32_t i = 0; i < n; i++) /* 小端源 → SPI 高字节先发 */
			swap_chunk[i] = __builtin_bswap16(src[idx + i]);
		t.length = (uint32_t)(n * sizeof(uint16_t) * 8); /* 本批位数 */
		t.tx_buffer = swap_chunk; /* 指向转换缓冲 */
		ret = spi_device_polling_transmit(spi, &t); /* 轮询发送本批 */
		assert(ret == ESP_OK);   /* 发送必须成功 */
		idx += n;                /* 推进已处理像素 */
	}
}

