/* SPDX-FileCopyrightText: 2026 Trap5
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Log on the microSD card (SPI bus shared with the display, CS 4). Without a card the log stays in RAM only.
 * Without a display there is no SPI bus, then the log always stays in RAM (CONFIG_BOOTBOX_SDLOG). */
#include <stdio.h>
#include <string.h>

#include "bootbox.h"

#if !CONFIG_BOOTBOX_SDLOG
bool sdlog_ready(void) { return false; }
void sdlog_line(const char *text) { (void)text; }
void sdlog_start(void) {}
#else
#include "driver/sdspi_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "sdmmc_cmd.h"

static const char *TAG = "sdlog";
#define PATH "/sd/bootbox.log"
#define LINE 112

static QueueHandle_t s_queue;
static bool s_ready = false;

bool sdlog_ready(void) { return s_ready; }

void sdlog_line(const char *text)
{
    if (!s_queue) return;
    char z[LINE];
    char t[24];
    bb_timestamp(t, sizeof t);
    snprintf(z, sizeof z, "%s %s", t, text);
    xQueueSend(s_queue, z, 0);
}

static void sd_task(void *arg)
{
    (void)arg;
    char z[LINE];
    for (;;) {
        if (xQueueReceive(s_queue, z, portMAX_DELAY) != pdTRUE) continue;
        if (!s_ready) continue;
        FILE *f = fopen(PATH, "a");
        if (!f) continue;
        fprintf(f, "%s\n", z);
        /* take further waiting lines along */
        while (xQueueReceive(s_queue, z, 0) == pdTRUE) fprintf(f, "%s\n", z);
        fclose(f);
    }
}

void sdlog_start(void)
{
    s_queue = xQueueCreate(16, LINE);
    esp_vfs_fat_sdmmc_mount_config_t mc = {
        .format_if_mount_failed = false,
        .max_files = 2,
        .allocation_unit_size = 16 * 1024,
    };
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    host.max_freq_khz = 10000;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = GPIO_NUM_4;
    slot.host_id = SPI2_HOST;
    sdmmc_card_t *card = NULL;
    esp_err_t r = esp_vfs_fat_sdspi_mount("/sd", &host, &slot, &mc, &card);
    if (r != ESP_OK) {
        ESP_LOGW(TAG, "No microSD (%s), log in RAM only", esp_err_to_name(r));
    } else {
        s_ready = true;
        ESP_LOGI(TAG, "microSD ready, %llu MB", ((uint64_t)card->csd.capacity) * card->csd.sector_size / (1024 * 1024));
    }
    xTaskCreate(sd_task, "sdlog", 3072, NULL, 2, NULL);
}
#endif
