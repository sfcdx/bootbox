/*
 * Uploaded logos (docs/en/systems-and-logos.md): computed in the browser at 20, 44 and 56 px (RGB565A8 like the
 * built-in ones) plus a PNG for the web UI, stored in 24 slots of 32 KB in the flash area "logos".
 *
 * New boxes have the area in their partition table (0x620000, 1.875 MB). Boxes flashed over USB before 1.0 have an
 * older table without it; the firmware then registers the same free area at runtime
 * (esp_partition_register_external), because the table cannot be changed safely over OTA.
 *
 * Layout of a slot: header (32 bytes) | 20 px | 44 px | 56 px | PNG. The display reads the images straight from
 * the mapped flash (mmap), it needs no RAM for them.
 *
 * Logo ids are "custom<N>"; the 0.x form "eigen<N>" is accepted (bb_logo_custom_slot).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <stdio.h>
#include <string.h>

#include "bootbox.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"

static const char *TAG = "logos";

#define AREA_START 0x620000
#define AREA_SIZE 0x1E0000
#define MAGIC 0x4C474242u /* "BBGL" */

static const esp_partition_t *s_part;
static const uint8_t *s_map; /* mapped area */
static esp_partition_mmap_handle_t s_map_h;
#if CONFIG_BOOTBOX_DISPLAY
static lv_image_dsc_t s_dsc[LOGO_SLOTS][3];
#endif
static bool s_valid[LOGO_SLOTS];
static uint32_t s_fresh; /* uploaded since the start, not saved to a system yet: do not hand out again */

typedef struct {
    uint32_t magic;
    uint32_t png_len;
    uint32_t crc; /* over the images and the PNG */
    uint32_t reserved[5];
} header_t;

#if CONFIG_BOOTBOX_DISPLAY
static const int SIZES[3] = {20, 44, 56};
#endif

static size_t image_bytes(int g) { return (size_t)g * (size_t)g * 3u; }

static size_t images_bytes(void) { return image_bytes(20) + image_bytes(44) + image_bytes(56); }

size_t logos_image_bytes(void) { return images_bytes(); }

static const uint8_t *slot_data(int i) { return s_map + (size_t)i * LOGO_SLOT_SIZE; }

static void check_slot(int i)
{
    const header_t *k = (const header_t *)slot_data(i);
    s_valid[i] = false;
    if (k->magic != MAGIC || k->png_len > LOGO_SLOT_SIZE - sizeof(header_t) - images_bytes()) return;
    const uint8_t *d = slot_data(i) + sizeof(header_t);
    if (esp_rom_crc32_le(0, d, (uint32_t)(images_bytes() + k->png_len)) != k->crc) return;
#if CONFIG_BOOTBOX_DISPLAY
    size_t off = 0;
    for (int g = 0; g < 3; g++) {
        lv_image_dsc_t *b = &s_dsc[i][g];
        memset(b, 0, sizeof *b);
        b->header.magic = LV_IMAGE_HEADER_MAGIC;
        b->header.cf = LV_COLOR_FORMAT_RGB565A8;
        b->header.w = (uint32_t)SIZES[g];
        b->header.h = (uint32_t)SIZES[g];
        b->header.stride = (uint32_t)SIZES[g] * 2u;
        b->data_size = (uint32_t)image_bytes(SIZES[g]);
        b->data = d + off;
        off += image_bytes(SIZES[g]);
    }
#endif
    s_valid[i] = true;
}

void logos_start(void)
{
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "logos");
    if (!s_part) {
        uint32_t size = 0;
        esp_flash_get_size(NULL, &size);
        if (size < AREA_START + AREA_SIZE) {
            ESP_LOGW(TAG, "Flash too small (%lu), no custom logos", (unsigned long)size);
            return;
        }
        /* only register when the area overlaps nothing in the table */
        esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, NULL);
        for (; it; it = esp_partition_next(it)) {
            const esp_partition_t *p = esp_partition_get(it);
            if (p->address < AREA_START + AREA_SIZE && p->address + p->size > AREA_START) {
                ESP_LOGW(TAG, "Area used by %s", p->label);
                esp_partition_iterator_release(it);
                return;
            }
        }
        if (esp_partition_register_external(NULL, AREA_START, AREA_SIZE, "logos", ESP_PARTITION_TYPE_DATA, 0x80,
                                            &s_part) != ESP_OK) {
            ESP_LOGE(TAG, "Area cannot be registered");
            s_part = NULL;
            return;
        }
        ESP_LOGI(TAG, "Old partition table: logo area registered at runtime");
    }
    if (esp_partition_mmap(s_part, 0, LOGO_SLOTS * LOGO_SLOT_SIZE, ESP_PARTITION_MMAP_DATA, (const void **)&s_map,
                           &s_map_h) != ESP_OK) {
        ESP_LOGE(TAG, "Mapping failed");
        s_part = NULL;
        return;
    }
    int n = 0;
    for (int i = 0; i < LOGO_SLOTS; i++) {
        check_slot(i);
        n += s_valid[i];
    }
    ESP_LOGI(TAG, "%d custom logos", n);
}

bool logos_ready(void) { return s_part != NULL; }

/* "custom3" (or "eigen3") -> 3, otherwise -1 */
static int slot_of(const char *name)
{
    int i = bb_logo_custom_slot(name);
    return i >= 0 && i < LOGO_SLOTS ? i : -1;
}

#if CONFIG_BOOTBOX_DISPLAY
const lv_image_dsc_t *logo_custom(const char *name, int size)
{
    int i = slot_of(name);
    if (i < 0 || !s_valid[i]) return NULL;
    return &s_dsc[i][size <= 20 ? 0 : size <= 44 ? 1 : 2];
}
#endif

const uint8_t *logos_png(const char *name, size_t *len)
{
    int i = slot_of(name);
    if (i < 0 || !s_valid[i]) return NULL;
    const header_t *k = (const header_t *)slot_data(i);
    *len = k->png_len;
    return slot_data(i) + sizeof(header_t) + images_bytes();
}

/* Is a slot used by a system? Only with the lock held. */
static bool in_use(int i)
{
    for (int p = 0; p < g_core.pc_n; p++)
        for (int s = 0; s < g_core.pc[p].sys_n; s++)
            if (bb_logo_custom_slot(g_core.pc[p].sys[s].logo) == i) return true;
    return false;
}

int logos_list(char *buf, size_t n)
{
    size_t p = 0;
    int k = 0;
    if (n) buf[0] = 0;
    for (int i = 0; i < LOGO_SLOTS; i++)
        if (s_valid[i] && p < n) p += (size_t)snprintf(buf + p, n - p, "%s\"" BB_LOGO_CUSTOM "%d\"", k++ ? "," : "", i);
    return k;
}

/* Writes a logo into a free slot. data = images (20, 44, 56) and PNG. Returns the slot or -1. */
int logos_write(const uint8_t *data, size_t len, const char **err)
{
    *err = NULL;
    if (!s_part) {
        *err = bb_tx(&g_core, "kein Logo-Bereich", "no logo area");
        return -1;
    }
    size_t png = len > images_bytes() ? len - images_bytes() : 0;
    if (len <= images_bytes() || png > LOGO_SLOT_SIZE - sizeof(header_t) - images_bytes()) {
        *err = bb_tx(&g_core, "Größe passt nicht", "wrong size");
        return -1;
    }
    static const uint8_t PNG_MAGIC[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (memcmp(data + images_bytes(), PNG_MAGIC, 8) != 0) {
        *err = bb_tx(&g_core, "kein PNG", "not a PNG");
        return -1;
    }
    int slot = -1;
    if (bb_lock()) {
        /* free: used by no system and not just uploaded; invalid slots first */
        for (int round = 0; round < 2 && slot < 0; round++)
            for (int i = 0; i < LOGO_SLOTS && slot < 0; i++)
                if (!in_use(i) && !(s_fresh & (1u << i)) && (round == 1 || !s_valid[i])) slot = i;
        bb_unlock();
    }
    if (slot < 0) {
        *err = bb_tx(&g_core, "alle Plätze belegt", "all slots in use");
        return -1;
    }
    header_t k = {.magic = MAGIC, .png_len = (uint32_t)png};
    k.crc = esp_rom_crc32_le(0, data, (uint32_t)len);
    size_t off = (size_t)slot * LOGO_SLOT_SIZE;
    s_valid[slot] = false; /* the display must not read it while it is written */
    esp_err_t e = esp_partition_erase_range(s_part, off, LOGO_SLOT_SIZE);
    if (e == ESP_OK) e = esp_partition_write(s_part, off + sizeof k, data, len);
    if (e == ESP_OK) e = esp_partition_write(s_part, off, &k, sizeof k); /* header last: half slots do not count */
    if (e != ESP_OK) {
        *err = bb_tx(&g_core, "Schreiben fehlgeschlagen", "write failed");
        return -1;
    }
    check_slot(slot);
    if (!s_valid[slot]) {
        *err = bb_tx(&g_core, "Prüfsumme falsch", "checksum wrong");
        return -1;
    }
    s_fresh |= 1u << slot;
    if (bb_lock()) {
#if CONFIG_BOOTBOX_DISPLAY
        bb_ui_logos_changed();
#endif
        bb_log(&g_core, bb_tx(&g_core, "Logo " BB_LOGO_CUSTOM "%d gespeichert", "Logo " BB_LOGO_CUSTOM "%d saved"), slot);
        bb_unlock();
    }
    return slot;
}
