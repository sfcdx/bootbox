/* SPDX-FileCopyrightText: 2026 Trap5
 * SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Variant without a display (CONFIG_BOOTBOX_DISPLAY=n, docs/en/headless.md), e.g. ESP32-C6-DevKitC-1-N8.
 * Replaces what the display does otherwise:
 * - Button (BOOT, GPIO 9): holding it for 3 s switches on the access point BootBox-XXXX for the setup.
 * - Access point without Wi-Fi: if the box does not find its Wi-Fi for CONFIG_BOOTBOX_AP_NO_WIFI_S seconds, the
 *   access point goes on by itself, and off again once the Wi-Fi is back and nobody used it for 30 s.
 * - Status LED (WS2812, GPIO 8): blue blinking while waking, yellow blinking with the access point, dim red
 *   without Wi-Fi, otherwise off.
 */
#include "bootbox.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if CONFIG_BOOTBOX_LED
#include "led_strip.h"
#endif

static const char *TAG = "headless";

#define BUTTON_MS 3000
#define AUTO_OFF_MS 30000
#define WAKE_MS 900

static volatile uint32_t s_wake_ms = 0; /* 0 = not right now */

void headless_wake(int pc)
{
    (void)pc;
    uint32_t t = bb_ms();
    s_wake_ms = t ? t : 1;
}

#if CONFIG_BOOTBOX_LED
static led_strip_handle_t s_led;
static uint32_t s_color = 0xFFFFFFFFu; /* last set, 0x00RRGGBB */

static void led_init(void)
{
    led_strip_config_t sc = {
        .strip_gpio_num = CONFIG_BOOTBOX_LED_GPIO,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    led_strip_rmt_config_t rc = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    if (led_strip_new_rmt_device(&sc, &rc, &s_led) != ESP_OK) {
        ESP_LOGW(TAG, "No status LED on GPIO %d", CONFIG_BOOTBOX_LED_GPIO);
        s_led = NULL;
    }
}

static void led_set(uint32_t color)
{
    if (!s_led || color == s_color) return;
    s_color = color;
    if (!color) {
        led_strip_clear(s_led);
        return;
    }
    led_strip_set_pixel(s_led, 0, (color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF);
    led_strip_refresh(s_led);
}

static void led_show(uint32_t now, bool connected, bool access_point)
{
    uint32_t w = s_wake_ms;
    if (w && now - w < WAKE_MS) {
        led_set(((now - w) / 150) % 2 ? 0 : 0x000030);
        return;
    }
    if (w) s_wake_ms = 0;
    if (access_point) led_set((now / 500) % 2 ? 0 : 0x281400);
    else if (!connected) led_set(0x100000);
    else led_set(0);
}
#endif

static void access_point_on(const char *why_de, const char *why_en)
{
    if (!bb_lock()) return;
    net_setup_start();
    bb_log(&g_core, bb_tx(&g_core, why_de, why_en));
    bb_unlock();
}

static void task(void *arg)
{
    (void)arg;
    uint32_t no_wifi_since = bb_ms(), button_since = 0, free_since = 0;
    bool button_done = false, auto_on = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(50));
        uint32_t now = bb_ms();
        bool connected = net_connected();
        bool ap = net_setup_active();

#if CONFIG_BOOTBOX_BUTTON_GPIO >= 0
        {
            if (gpio_get_level((gpio_num_t)CONFIG_BOOTBOX_BUTTON_GPIO) == 0) {
                if (!button_since) button_since = now ? now : 1;
                if (!button_done && now - button_since >= BUTTON_MS) {
                    button_done = true;
                    auto_on = false; /* on by hand: stays on until the setup ends */
                    if (!ap) access_point_on("Taste: Zugangspunkt an", "Button: access point on");
                }
            } else {
                button_since = 0;
                button_done = false;
            }
        }
#endif

        if (connected || ap) no_wifi_since = now;
#if CONFIG_BOOTBOX_AP_NO_WIFI_S > 0
        if (!ap && now - no_wifi_since >= CONFIG_BOOTBOX_AP_NO_WIFI_S * 1000u) {
            auto_on = true;
            access_point_on("Kein WLAN, Zugangspunkt an", "No Wi-Fi, access point on");
        }
#endif

        /* switched on by itself: off again when the Wi-Fi is back and nobody was connected for a while */
        if (auto_on && ap && connected) {
            if (!free_since) free_since = now ? now : 1;
            if (now - free_since >= AUTO_OFF_MS) {
                net_setup_leave(); /* only when nobody is connected to the access point */
                free_since = 0;
            }
        } else {
            free_since = 0;
        }
        if (!net_setup_active()) auto_on = false;

#if CONFIG_BOOTBOX_LED
        led_show(now, connected, net_setup_active());
#endif
    }
}

void headless_start(void)
{
#if CONFIG_BOOTBOX_BUTTON_GPIO >= 0
    gpio_config_t g = {
        .pin_bit_mask = 1ULL << CONFIG_BOOTBOX_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&g);
#endif
#if CONFIG_BOOTBOX_LED
    led_init();
#endif
    xTaskCreate(task, "headless", 3072, NULL, 3, NULL);
    ESP_LOGI(TAG, "Without display: button GPIO %d, access point after %d s without Wi-Fi", CONFIG_BOOTBOX_BUTTON_GPIO,
             CONFIG_BOOTBOX_AP_NO_WIFI_S);
}
