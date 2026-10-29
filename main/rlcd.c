#include <string.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_io_spi.h"
#include "esp_log.h"
#include "rlcd.h"

static const char *TAG = "rlcd";

#define PIN_MOSI 12
#define PIN_SCK  11
#define PIN_DC   5
#define PIN_CS   40
#define PIN_RST  41

#define FB_LEN ((RLCD_W * RLCD_H) / 8)

static esp_lcd_panel_io_handle_t s_io;
static uint8_t *s_fb;

static void send_cmd(uint8_t cmd)
{
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_io, cmd, NULL, 0));
}

static void send_byte(uint8_t d)
{
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_io, -1, &d, 1));
}

static void send_data(const uint8_t *d, size_t n)
{
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_color(s_io, -1, d, n));
}

static void reset_panel(void)
{
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
}

/* 初始化序列与微雪示例 display_bsp.cpp 保持一致，逐条照抄，勿随意改动 */
static void panel_init_seq(void)
{
    send_cmd(0xD6); send_byte(0x17); send_byte(0x02);          // NVM load control
    send_cmd(0xD1); send_byte(0x01);                           // booster enable
    send_cmd(0xC0); send_byte(0x11); send_byte(0x04);          // gate voltage
    send_cmd(0xC1); send_byte(0x69); send_byte(0x69); send_byte(0x69); send_byte(0x69); // VSHP
    send_cmd(0xC2); send_byte(0x19); send_byte(0x19); send_byte(0x19); send_byte(0x19);
    send_cmd(0xC4); send_byte(0x4B); send_byte(0x4B); send_byte(0x4B); send_byte(0x4B);
    send_cmd(0xC5); send_byte(0x19); send_byte(0x19); send_byte(0x19); send_byte(0x19);
    send_cmd(0xD8); send_byte(0x80); send_byte(0xE9);
    send_cmd(0xB2); send_byte(0x02);
    send_cmd(0xB3); send_byte(0xE5); send_byte(0xF6); send_byte(0x05); send_byte(0x46);
    send_byte(0x77); send_byte(0x77); send_byte(0x77); send_byte(0x77);
    send_byte(0x76); send_byte(0x45);
    send_cmd(0xB4); send_byte(0x05); send_byte(0x46); send_byte(0x77); send_byte(0x77);
    send_byte(0x77); send_byte(0x77); send_byte(0x76); send_byte(0x45);
    send_cmd(0x62); send_byte(0x32); send_byte(0x03); send_byte(0x1F);
    send_cmd(0xB7); send_byte(0x13);
    send_cmd(0xB0); send_byte(0x64);
    send_cmd(0x11);                                            // sleep out
    vTaskDelay(pdMS_TO_TICKS(200));
    send_cmd(0xC9); send_byte(0x00);
    send_cmd(0x36); send_byte(0x48);                           // MADCTL
    send_cmd(0x3A); send_byte(0x11);                           // 1bpp
    send_cmd(0xB9); send_byte(0x20);
    send_cmd(0xB8); send_byte(0x29);
    send_cmd(0x21);                                            // 反显关
    send_cmd(0x2A); send_byte(0x12); send_byte(0x2A);          // 列地址
    send_cmd(0x2B); send_byte(0x00); send_byte(0xC7);          // 行地址
    send_cmd(0x35); send_byte(0x00);
    send_cmd(0xD0); send_byte(0xFF);
    send_cmd(0x38);
    send_cmd(0x29);                                            // display on
}

esp_err_t rlcd_init(void)
{
    spi_bus_config_t buscfg = { 0 };
    buscfg.miso_io_num     = -1;
    buscfg.mosi_io_num     = PIN_MOSI;
    buscfg.sclk_io_num     = PIN_SCK;
    buscfg.quadwp_io_num   = -1;
    buscfg.quadhd_io_num   = -1;
    buscfg.max_transfer_sz = FB_LEN + 64;
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI3_HOST, &buscfg, SPI_DMA_CH_AUTO),
                        TAG, "spi bus init failed");

    esp_lcd_panel_io_spi_config_t io_cfg = { 0 };
    io_cfg.dc_gpio_num       = PIN_DC;
    io_cfg.cs_gpio_num       = PIN_CS;
    io_cfg.pclk_hz           = 10 * 1000 * 1000;
    io_cfg.lcd_cmd_bits      = 8;
    io_cfg.lcd_param_bits    = 8;
    io_cfg.spi_mode          = 0;
    io_cfg.trans_queue_depth = 10;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI3_HOST,
                                                 &io_cfg, &s_io),
                        TAG, "panel io init failed");

    gpio_config_t io = { 0 };
    io.intr_type    = GPIO_INTR_DISABLE;
    io.mode         = GPIO_MODE_OUTPUT;
    io.pin_bit_mask = 1ULL << PIN_RST;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.pull_up_en   = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&io));

    s_fb = heap_caps_malloc(FB_LEN, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_fb) {
        s_fb = heap_caps_malloc(FB_LEN, MALLOC_CAP_8BIT);
    }
    if (!s_fb) {
        ESP_LOGE(TAG, "no memory for framebuffer");
        return ESP_ERR_NO_MEM;
    }
    memset(s_fb, 0xFF, FB_LEN);

    reset_panel();
    panel_init_seq();
    ESP_LOGI(TAG, "ST7305 ready, %dx%d, fb=%d bytes", RLCD_W, RLCD_H, FB_LEN);
    return ESP_OK;
}

void rlcd_fill(bool white)
{
    memset(s_fb, white ? 0xFF : 0x00, FB_LEN);
    rlcd_blit(NULL);
}

void rlcd_blit(const uint8_t *canvas)
{
    if (!s_io || !s_fb) {
        return;
    }

    if (canvas) {
        /* 行优先 1bpp (1=白) -> ST7305 竖排块格式，见官方 RLCD_SetLandscapePixel */
        const int row_bytes = RLCD_W / 8;
        memset(s_fb, 0xFF, FB_LEN);
        for (int y = 0; y < RLCD_H; y++) {
            const uint8_t *row = canvas + y * row_bytes;
            const int inv_y   = RLCD_H - 1 - y;
            const int block_y = inv_y >> 2;
            const int ly      = inv_y & 3;
            for (int x = 0; x < RLCD_W; x++) {
                if (row[x >> 3] & (0x80 >> (x & 7))) {
                    continue;   /* 白：默认已置 1 */
                }
                const uint32_t idx  = ((uint32_t)(x >> 1) * (RLCD_H / 4)) + block_y;
                const uint8_t  mask = (uint8_t)(1u << (7 - ((ly << 1) | (x & 1))));
                s_fb[idx] &= (uint8_t)~mask;
            }
        }
    }

    send_cmd(0x2A); send_byte(0x12); send_byte(0x2A);
    send_cmd(0x2B); send_byte(0x00); send_byte(0xC7);
    send_cmd(0x2C);
    send_data(s_fb, FB_LEN);
}
