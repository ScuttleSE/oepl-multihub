// The board's ST7789 screen (172x320, used in landscape): a status page, redrawn once a second.
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bridge.h"
#include "font.h"

#if CONFIG_BRIDGE_TFT

static const char *TAG = "TFT";
#define W 320
#define H 172
#define PAD 8

#define RGB(r, g, b) ((uint16_t) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_BG RGB(0, 0, 0)
#define C_TEXT RGB(225, 225, 225)
#define C_DIM RGB(120, 120, 120)
#define C_OK RGB(60, 200, 90)
#define C_WARN RGB(240, 190, 40)
#define C_BAD RGB(235, 60, 60)
#define C_TITLE RGB(80, 170, 255)

static esp_lcd_panel_handle_t panel;
static uint16_t line[W * 32];  // one text line at a time, big enough for font_big

static uint16_t blend(uint16_t fg, uint16_t bg, uint8_t a) {  // a: 0..15
    const int r = (((fg >> 11) & 31) * a + ((bg >> 11) & 31) * (15 - a)) / 15;
    const int g = (((fg >> 5) & 63) * a + ((bg >> 5) & 63) * (15 - a)) / 15;
    const int b = ((fg & 31) * a + (bg & 31) * (15 - a)) / 15;
    const uint16_t c = (r << 11) | (g << 5) | b;
    return (c >> 8) | (c << 8);  // the panel wants big-endian pixels
}

static int text(const font_t *f, int x, const char *s, uint16_t fg) {
    const int bytes = (f->w * f->h + 1) / 2;
    for (; *s && x + f->w <= W; s++, x += f->w) {
        const unsigned char c = (*s < 32 || *s > 126) ? '?' : *s;
        const uint8_t *g = f->data + (c - 32) * bytes;
        for (int i = 0; i < f->w * f->h; i++) {
            const uint8_t a = (i & 1) ? g[i / 2] & 15 : g[i / 2] >> 4;
            if (a) line[(i / f->w) * W + x + i % f->w] = blend(fg, C_BG, a);
        }
    }
    return x;
}

// One row of the page: a label in grey, then the value in its colour
static void row(int *y, const font_t *f, const char *label, const char *value, uint16_t colour) {
    memset(line, 0, W * f->h * 2);
    int x = PAD;
    if (label) x = text(&font_small, x, label, C_DIM) + 4;
    text(f, x, value, colour);
    esp_lcd_panel_draw_bitmap(panel, 0, *y, W, *y + f->h, line);
    *y += f->h + 2;
}

static void clear(int y0, int y1) {
    memset(line, 0, sizeof(line));
    for (int y = y0; y < y1; y += 32) esp_lcd_panel_draw_bitmap(panel, 0, y, W, y + 32 < y1 ? y + 32 : y1, line);
}

static void fmtBytes(char *buf, size_t len, uint64_t n) {
    if (n < 10000) snprintf(buf, len, "%llu B", n);
    else if (n < 10000000) snprintf(buf, len, "%llu KB", n / 1024);
    else snprintf(buf, len, "%llu MB", n / (1024 * 1024));
}

static void draw(void) {
    bridge_status_t st;
    bridgeStatus(&st);
    char a[64], b[24], c[24];
    int y = PAD;
    row(&y, &font_big, NULL, st.hostname, C_TITLE);
    y += 4;

    if (st.wifiUp) {
        snprintf(a, sizeof(a), "%.20s %d dBm", st.ssid, st.rssi);
        row(&y, &font_small, "Wi-Fi", a, st.rssi > -70 ? C_OK : C_WARN);
        snprintf(a, sizeof(a), "%s:%d", st.ip, CONFIG_BRIDGE_TCP_PORT);
        row(&y, &font_small, "IP   ", a, C_TEXT);
    } else {
        row(&y, &font_small, "Wi-Fi", st.ssid[0] ? "connecting..." : "not set up", C_BAD);
        row(&y, &font_small, "IP   ", "-", C_DIM);
    }
    if (st.hostIp[0]) row(&y, &font_small, "Addon", st.hostIp, C_OK);
    else row(&y, &font_small, "Addon", "waiting for connection", C_WARN);
    row(&y, &font_small, "Radio", st.fast ? "C6 link up (v2, 2 Mbaud)" : "C6 idle (115200)", st.fast ? C_OK : C_DIM);
    fmtBytes(b, sizeof(b), st.bytesToC6);
    fmtBytes(c, sizeof(c), st.bytesFromC6);
    snprintf(a, sizeof(a), "%s out, %s in", b, c);
    row(&y, &font_small, "Data ", a, C_TEXT);
    const uint32_t up = esp_timer_get_time() / 1000000;
    snprintf(a, sizeof(a), "%lud %02lu:%02lu:%02lu  fw %s", up / 86400, up / 3600 % 24, up / 60 % 60, up % 60,
             CONFIG_BRIDGE_FW_VERSION);
    row(&y, &font_small, "Up   ", a, C_DIM);
    if (y < H) clear(y, H);
}

static void tft_task(void *arg) {
    clear(0, H);
    gpio_set_level(CONFIG_BRIDGE_TFT_BL, 1);
    for (;;) {
        draw();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void displayStart(void) {
    const gpio_config_t bl = {.pin_bit_mask = 1ULL << CONFIG_BRIDGE_TFT_BL, .mode = GPIO_MODE_OUTPUT};
    gpio_config(&bl);
    gpio_set_level(CONFIG_BRIDGE_TFT_BL, 0);

    const spi_bus_config_t bus = {.mosi_io_num = CONFIG_BRIDGE_TFT_MOSI, .miso_io_num = -1,
                                  .sclk_io_num = CONFIG_BRIDGE_TFT_SCLK, .quadwp_io_num = -1, .quadhd_io_num = -1,
                                  .max_transfer_sz = sizeof(line)};
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) {
        ESP_LOGE(TAG, "no SPI bus");
        return;
    }
    esp_lcd_panel_io_handle_t io;
    const esp_lcd_panel_io_spi_config_t iocfg = {.dc_gpio_num = CONFIG_BRIDGE_TFT_DC, .cs_gpio_num = CONFIG_BRIDGE_TFT_CS,
                                                 .pclk_hz = 40 * 1000 * 1000, .lcd_cmd_bits = 8, .lcd_param_bits = 8,
                                                 .spi_mode = 0, .trans_queue_depth = 4};
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t) SPI2_HOST, &iocfg, &io));
    const esp_lcd_panel_dev_config_t pcfg = {.reset_gpio_num = CONFIG_BRIDGE_TFT_RST,
                                             .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR, .bits_per_pixel = 16};
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io, &pcfg, &panel));
    esp_lcd_panel_reset(panel);
    esp_lcd_panel_init(panel);
#if CONFIG_BRIDGE_TFT_INVERT
    esp_lcd_panel_invert_color(panel, true);
#endif
    // landscape: the 172-pixel side is offset by 34 in the controller's 240-pixel RAM
    esp_lcd_panel_swap_xy(panel, true);
#if CONFIG_BRIDGE_TFT_FLIP
    esp_lcd_panel_mirror(panel, false, true);
#else
    esp_lcd_panel_mirror(panel, true, false);
#endif
    esp_lcd_panel_set_gap(panel, 0, 34);
    esp_lcd_panel_disp_on_off(panel, true);
    xTaskCreate(tft_task, "tft", 4096, NULL, 3, NULL);
}

#else
void displayStart(void) {}
#endif
