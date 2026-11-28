/*
 * BootBox: boot choice over Wi-Fi for one or more PCs. See README.md and docs/en/.
 * Start-up: load NVS, display, core and UI, microSD, Wi-Fi, HTTP, tick.
 * Without a display (CONFIG_BOOTBOX_DISPLAY=n): core, Wi-Fi, HTTP, tick, plus button and status LED (headless.c).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "bootbox.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#if CONFIG_BOOTBOX_DISPLAY
#include "esp_lvgl_port.h"
#endif
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "bootbox";

bb_t g_core;

#if CONFIG_BOOTBOX_DISPLAY
bool bb_lock(void) { return lvgl_port_lock(0); }
void bb_unlock(void) { lvgl_port_unlock(); }
#else
/* recursive like the lock of the LVGL port: locked parts call functions that lock themselves */
static SemaphoreHandle_t s_lock;
bool bb_lock(void) { return xSemaphoreTakeRecursive(s_lock, portMAX_DELAY) == pdTRUE; }
void bb_unlock(void) { xSemaphoreGiveRecursive(s_lock); }
#endif

uint32_t bb_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

int64_t bb_unix_local(void)
{
    time_t now = time(NULL);
    if (now < 1700000000) return 0; /* no NTP time yet */
    struct tm l;
    localtime_r(&now, &l);
    int local_min = l.tm_hour * 60 + l.tm_min;
    int utc_min = (int)((now / 60) % 1440);
    int offset = local_min - utc_min;
    if (offset > 720) offset -= 1440;
    if (offset < -720) offset += 1440;
    return (int64_t)now + offset * 60;
}

void bb_clock(char *buf, int n)
{
    int64_t t = bb_unix_local();
    if (!t) {
        buf[0] = 0;
        return;
    }
    snprintf(buf, (size_t)n, "%02d:%02d", (int)((t / 3600) % 24), (int)((t / 60) % 60));
}

void bb_timestamp(char *buf, int n)
{
    time_t now = time(NULL);
    if (now < 1700000000) {
        uint32_t s = bb_ms() / 1000;
        snprintf(buf, (size_t)n, "+%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
        return;
    }
    struct tm l;
    localtime_r(&now, &l);
    strftime(buf, (size_t)n, "%Y-%m-%d %H:%M:%S", &l);
}

/* Core hooks: always run with the lock held */
static void h_wake(void *c, int pc)
{
    (void)c;
    net_wake(pc);
#if !CONFIG_BOOTBOX_DISPLAY
    headless_wake(pc);
#endif
}
#if CONFIG_BOOTBOX_DISPLAY
static void h_changed(void *c) { (void)c; bb_ui_update(); }
#endif
static void h_log(void *c, const char *t)
{
    (void)c;
    ESP_LOGI(TAG, "%s", t);
    sdlog_line(t);
}
static void h_settings(void *c) { (void)c; settings_save(&g_core.settings); }
static void h_pc(void *c, int pc) { (void)c; settings_save_pc(&g_core, pc); }
static void h_pcs(void *c) { (void)c; settings_save_pcs(&g_core); }

/* UI: platform */
static const char *p_version(void) { return esp_app_get_description()->version; }
#if CONFIG_BOOTBOX_DISPLAY
static int p_scan(bb_ui_network_t *l, int max) { return net_scan(l, max); }
#endif

static void tick_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (bb_lock()) {
            bb_set_time(&g_core, bb_ms(), bb_unix_local());
            bb_tick(&g_core, bb_ms());
            bb_unlock();
        }
    }
}

static void ota_confirm(void *arg)
{
    (void)arg;
    /* A new image counts as good when it runs for 60 s and has Wi-Fi; otherwise roll back on the next start */
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(running, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
        for (int i = 0; i < 60 && !net_connected(); i++) vTaskDelay(pdMS_TO_TICKS(1000));
        if (net_connected()) {
            esp_ota_mark_app_valid_cancel_rollback();
            ESP_LOGI(TAG, "New firmware confirmed");
        } else {
            ESP_LOGE(TAG, "No Wi-Fi with the new firmware, rolling back");
            esp_ota_mark_app_invalid_rollback_and_reboot();
        }
    }
    vTaskDelete(NULL);
}

void app_main(void)
{
#if !CONFIG_BOOTBOX_DISPLAY
    s_lock = xSemaphoreCreateRecursiveMutex();
#endif
    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("sdspi_transaction", ESP_LOG_WARN);
    esp_err_t r = nvs_flash_init();
    if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        r = nvs_flash_init();
    }
    ESP_ERROR_CHECK(r);

    /* Build the core without hooks, then load: loading saves nothing back */
    bb_core_init(&g_core, NULL, NULL, bb_ms());
    bool taken_over = settings_load(&g_core);
    bb_set_settings(&g_core, &g_core.settings); /* check limits */
    for (int i = 0; i < g_core.pc_n; i++) bb_pc_runtime_init(&g_core, i);

    logos_start();
#if CONFIG_BOOTBOX_DISPLAY
    display_start();
#endif

    bb_hooks_t h = {
        .wake = h_wake,
#if CONFIG_BOOTBOX_DISPLAY
        .changed = h_changed,
#endif
        .log = h_log,
        .save_settings = h_settings,
        .save_pc = h_pc,
        .save_pcs = h_pcs,
    };
#if CONFIG_BOOTBOX_DISPLAY
    bb_ui_platform_t p = {
        .brightness = display_brightness,
        .clock = bb_clock,
        .wifi_info = net_info,
        .version = p_version,
        .ap_name = net_ap_name,
        .logo_custom = logo_custom,
        .setup_start = net_setup_start,
        .setup_stop = net_setup_leave,
        .wifi_scan = p_scan,
        .wifi_connect = net_connect,
    };
#endif
    if (bb_lock()) {
        g_core.hooks = h;
        if (taken_over) settings_save_pcs(&g_core); /* 0.x taken over: save in the new format */
#if CONFIG_BOOTBOX_DISPLAY
        bb_ui_start(&g_core, &p);
#endif
        bb_log(&g_core, bb_tx(&g_core, "BootBox %s gestartet", "BootBox %s started"), p_version());
        if (taken_over)
            bb_log(&g_core, bb_tx(&g_core, "Einstellungen der Fassung 0.x übernommen", "Settings of version 0.x taken over"));
        bb_unlock();
    }

    sdlog_start();
    net_start();
    web_start();
    net_tasks_start();
#if CONFIG_BOOTBOX_DISPLAY
    if (net_setup_active() && bb_lock()) {
        bb_ui_show_setup();
        bb_unlock();
    }
#else
    headless_start();
#endif
    xTaskCreate(tick_task, "tick", 4096, NULL, 4, NULL);
    xTaskCreate(ota_confirm, "ota_ok", 3072, NULL, 2, NULL);
    ESP_LOGI(TAG, "Ready, free heap %lu", (unsigned long)esp_get_free_heap_size());
}
