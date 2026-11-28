/* SPDX-FileCopyrightText: 2026 Trap5
 * SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Display (JD9853, SPI), touch (AXS5106L, I2C), backlight and LVGL port.
 * Pins as in the Waveshare demo (docs/en/hardware.md):
 * SPI2 SCLK 1, MOSI 2, MISO 3; LCD CS 14, DC 15, RST 22, BL 23; I2C SDA 18, SCL 19; touch INT 21, RST 20.
 * The microSD card is on the same SPI bus (CS 4), see sdlog.c.
 */
#include "bootbox.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_jd9853.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch_axs5106.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"

static const char *TAG = "display";

#define LCD_H 172
#define LCD_V 320
#define PIN_SCLK GPIO_NUM_1
#define PIN_MOSI GPIO_NUM_2
#define PIN_MISO GPIO_NUM_3
#define PIN_LCD_CS GPIO_NUM_14
#define PIN_LCD_DC GPIO_NUM_15
#define PIN_LCD_RST GPIO_NUM_22
#define PIN_LCD_BL GPIO_NUM_23
#define PIN_SDA GPIO_NUM_18
#define PIN_SCL GPIO_NUM_19
#define PIN_TP_INT GPIO_NUM_21
#define PIN_TP_RST GPIO_NUM_20

static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_touch_handle_t s_touch;

/* debug finger: a second pointer device moved by the API */
static volatile int s_d_x, s_d_y, s_d_x2, s_d_y2, s_d_ms = 0;
static volatile int64_t s_d_start = 0;

/* count real touches (not the debug finger): /api/status shows whether someone taps the device */
static volatile uint32_t s_touch_n = 0, s_touch_ms = 0;
static volatile int16_t s_touch_x = -1, s_touch_y = -1;

static void touched_cb(lv_event_t *e)
{
    lv_point_t p;
    lv_indev_get_point(lv_event_get_target(e), &p);
    s_touch_n++;
    s_touch_x = (int16_t)p.x;
    s_touch_y = (int16_t)p.y;
    s_touch_ms = (uint32_t)(esp_timer_get_time() / 1000);
}

void display_touches(uint32_t *n, int *x, int *y, uint32_t *ms)
{
    *n = s_touch_n;
    *x = s_touch_x;
    *y = s_touch_y;
    *ms = s_touch_ms;
}

static void debug_read(lv_indev_t *in, lv_indev_data_t *d)
{
    (void)in;
    int64_t t = esp_timer_get_time() / 1000 - s_d_start;
    if (s_d_start && t >= 0 && t < s_d_ms) {
        /* when dragging: hold first (long press), then move to the target in 300 ms */
        int hold = s_d_ms - 300;
        int k = t <= hold ? 0 : (int)((t - hold) * 100 / 300);
        if (s_d_x == s_d_x2 && s_d_y == s_d_y2) k = 0;
        d->point.x = s_d_x + (s_d_x2 - s_d_x) * k / 100;
        d->point.y = s_d_y + (s_d_y2 - s_d_y) * k / 100;
        d->state = LV_INDEV_STATE_PRESSED;
    } else {
        d->point.x = s_d_x2;
        d->point.y = s_d_y2;
        d->state = LV_INDEV_STATE_RELEASED;
    }
}

void display_tap(int x, int y, int x2, int y2, int ms)
{
    s_d_x = x;
    s_d_y = y;
    s_d_x2 = x2;
    s_d_y2 = y2;
    s_d_ms = ms < 30 ? 30 : ms;
    s_d_start = esp_timer_get_time() / 1000;
}

static void backlight_init(void)
{
    ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer_num = LEDC_TIMER_0,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    ledc_channel_config_t c = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .intr_type = LEDC_INTR_DISABLE,
        .gpio_num = PIN_LCD_BL,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&c));
}

void display_brightness(uint8_t percent)
{
    if (percent > 100) percent = 100;
    uint32_t duty = (uint32_t)percent * 1023u / 100u;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

void display_start(void)
{
    spi_bus_config_t bus = {
        .sclk_io_num = PIN_SCLK,
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = PIN_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H * 40 * 2 + 64,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_cfg = JD9853_PANEL_IO_SPI_CONFIG(PIN_LCD_CS, PIN_LCD_DC, NULL, NULL);
    io_cfg.pclk_hz = 80 * 1000 * 1000;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &s_io));
    esp_lcd_panel_dev_config_t pcfg = {
        .reset_gpio_num = PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_jd9853(s_io, &pcfg, &s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(s_panel, false, false));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(s_panel, 34, 0));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));

    i2c_master_bus_config_t i2c = {
        .i2c_port = 0,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t i2c_bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c, &i2c_bus));
    i2c_device_config_t dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ESP_LCD_TOUCH_IO_I2C_AXS5106_ADDRESS,
        .scl_speed_hz = 400000,
    };
    i2c_master_dev_handle_t tp_dev;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(i2c_bus, &dev, &tp_dev));
    esp_lcd_touch_config_t tcfg = {
        .x_max = LCD_H,
        .y_max = LCD_V,
        .rst_gpio_num = PIN_TP_RST,
        .int_gpio_num = PIN_TP_INT,
        .flags = {.swap_xy = 0, .mirror_x = 1, .mirror_y = 0},
    };
    if (esp_lcd_touch_new_i2c_axs5106(tp_dev, &tcfg, &s_touch) != ESP_OK) {
        ESP_LOGE(TAG, "Touch not found");
        s_touch = NULL;
    }

    backlight_init();

    const lvgl_port_cfg_t lcfg = {
        .task_priority = 4,
        .task_stack = 12 * 1024,
        .task_affinity = -1,
        .task_max_sleep_ms = 500,
        .timer_period_ms = 5,
    };
    ESP_ERROR_CHECK(lvgl_port_init(&lcfg));
    lvgl_port_display_cfg_t dcfg = {
        .io_handle = s_io,
        .panel_handle = s_panel,
        .buffer_size = LCD_H * 40,
        .double_buffer = true,
        .hres = LCD_H,
        .vres = LCD_V,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = {.swap_xy = false, .mirror_x = false, .mirror_y = false},
        .flags = {.buff_dma = true, .swap_bytes = true},
    };
    lv_display_t *disp = lvgl_port_add_disp(&dcfg);
    if (s_touch) {
        const lvgl_port_touch_cfg_t tc = {.disp = disp, .handle = s_touch};
        lv_indev_t *in = lvgl_port_add_touch(&tc);
        /* The port reads the touch only on interrupt (event mode). If an INT pulse gets lost, the release comes
         * too late or a tap is missing entirely. So poll regularly, the interrupt wakes in addition. */
        if (in && lvgl_port_lock(0)) {
            lv_indev_set_mode(in, LV_INDEV_MODE_TIMER);
            lv_timer_set_period(lv_indev_get_read_timer(in), 10);
            lv_indev_set_long_press_time(in, 450);
            lv_indev_add_event_cb(in, touched_cb, LV_EVENT_PRESSED, NULL);
            lvgl_port_unlock();
        }
    }
    if (bb_lock()) {
        lv_indev_t *dg = lv_indev_create();
        lv_indev_set_type(dg, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(dg, debug_read);
        lv_indev_set_display(dg, disp);
        lv_indev_set_long_press_time(dg, 450);
        bb_unlock();
    }
    ESP_LOGI(TAG, "Display and touch ready");
}
