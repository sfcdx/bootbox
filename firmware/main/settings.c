/*
 * Settings, PCs with their systems and queue, and the Wi-Fi credentials in NVS (namespace "bootbox").
 *
 * Every PC is stored as JSON under "pc0" to "pc3", the number of PCs under "pc_n". Older firmware used German
 * key and field names; they are still read (see "Legacy names from 0.x" below), and every write uses the new
 * names, so a box keeps its PCs, systems, queue and settings across the update to 1.0.
 *
 * A box with the keys of the single-PC firmware 0.x (std, schlange, lmac, lip) is taken over on the first start:
 * one PC "Gaming-PC" with Windows, Omarchy and Bazzite, default, queue, MAC and IP as before. Those old keys stay in
 * place, so a rollback to an old version over OTA keeps working.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bootbox.h"
#include "cJSON.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "settings";
#define NS "bootbox"
#define PC_FORMAT 2 /* "v" in the per-PC JSON: 1 = 0.x names, 2 = English names */

bb_device_t g_device;

/* ------------------------------------------------------------ Legacy names from 0.x (read only) */

/* NVS keys of the box settings: new key, 0.x key (read as fallback, never written) */
#define KEY_BRIGHTNESS "bright"
#define KEY_BRIGHTNESS_0X "hell"
#define KEY_SCREENSAVER "saver_s"
#define KEY_SCREENSAVER_0X "aus"
#define KEY_COUNTDOWN "countdown"
#define KEY_COUNTDOWN_0X "warte"
#define KEY_LANGUAGE "lang"
#define KEY_LANGUAGE_0X "sprache"
#define KEY_SAVER_BRIGHTNESS "saver_bri"
#define KEY_SAVER_BRIGHTNESS_0X "schoner"
#define KEY_SCREEN_OFF "off_s"

/* Fields of the per-PC JSON (format 1 used these short German names) */
static const char *const LEGACY_FIELDS[][2] = {
    {"default", "std"},  {"hidden", "aus"}, {"systems", "sys"}, {"queue", "ws"}, /* PC */
    {"id", "k"},         {"name", "n"},     {"logo", "l"},      {"color", "f"},  {"efi", "e"}, /* system */
};

/* Keys of the single-PC firmware 0.x (before per-PC JSON): default (i8), queue (blob of i8), MAC (blob), IP */
#define KEY_0X_DEFAULT "std"
#define KEY_0X_QUEUE "schlange"
#define KEY_0X_MAC "lmac"
#define KEY_0X_IP "lip"

/* ------------------------------------------------------------ Helpers */

static nvs_handle_t open_ns(nvs_open_mode_t m)
{
    nvs_handle_t h = 0;
    if (nvs_open(NS, m, &h) != ESP_OK) return 0;
    return h;
}

/* Field of a stored object: new name first, then the format 1 name */
static const cJSON *field(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (v) return v;
    for (size_t i = 0; i < sizeof LEGACY_FIELDS / sizeof LEGACY_FIELDS[0]; i++)
        if (strcmp(LEGACY_FIELDS[i][0], key) == 0) return cJSON_GetObjectItemCaseSensitive(o, LEGACY_FIELDS[i][1]);
    return NULL;
}

static bool read_u8(nvs_handle_t h, const char *key, const char *old, uint8_t *v)
{
    return nvs_get_u8(h, key, v) == ESP_OK || nvs_get_u8(h, old, v) == ESP_OK;
}

static void copy_str(char *dst, size_t n, const cJSON *o)
{
    if (cJSON_IsString(o)) snprintf(dst, n, "%s", o->valuestring);
}

/* ------------------------------------------------------------ PC <-> JSON */

static char *pc_to_json(const bb_t *bb, int i)
{
    const bb_pc_t *p = &bb->pc[i];
    cJSON *j = cJSON_CreateObject();
    cJSON_AddNumberToObject(j, "v", PC_FORMAT);
    cJSON_AddStringToObject(j, "name", p->name);
    if (p->mac_set) {
        char m[18];
        bb_mac_text(p->mac, m);
        cJSON_AddStringToObject(j, "mac", m);
    }
    cJSON_AddStringToObject(j, "ip", p->ip);
    cJSON_AddStringToObject(j, "default", p->sys[p->default_os].id);
    if (p->hidden) cJSON_AddTrueToObject(j, "hidden"); /* missing = visible */
    cJSON *sys = cJSON_AddArrayToObject(j, "systems");
    for (int k = 0; k < p->sys_n; k++) {
        cJSON *s = cJSON_CreateObject();
        cJSON_AddStringToObject(s, "id", p->sys[k].id);
        cJSON_AddStringToObject(s, "name", p->sys[k].name);
        cJSON_AddStringToObject(s, "logo", p->sys[k].logo);
        cJSON_AddNumberToObject(s, "color", p->sys[k].color);
        cJSON_AddStringToObject(s, "efi", p->sys[k].efi);
        cJSON_AddItemToArray(sys, s);
    }
    cJSON *q = cJSON_AddArrayToObject(j, "queue");
    for (int k = 0; k < p->queue_n; k++) cJSON_AddItemToArray(q, cJSON_CreateString(p->sys[p->queue[k]].id));
    char *t = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    return t;
}

/* Reads format 2 and format 1 (0.9.x) */
static bool pc_from_json(bb_pc_t *p, const char *text)
{
    cJSON *j = cJSON_Parse(text);
    if (!j) return false;
    memset(p, 0, sizeof *p);
    copy_str(p->name, sizeof p->name, field(j, "name"));
    if (!p->name[0]) snprintf(p->name, sizeof p->name, "PC");
    const cJSON *m = field(j, "mac");
    if (cJSON_IsString(m) && bb_mac_parse(m->valuestring, p->mac)) p->mac_set = true;
    copy_str(p->ip, sizeof p->ip, field(j, "ip"));
    const cJSON *s;
    cJSON_ArrayForEach(s, field(j, "systems"))
    {
        if (p->sys_n >= BB_SYSTEMS_MAX) break;
        bb_system_t *z = &p->sys[p->sys_n];
        memset(z, 0, sizeof *z);
        copy_str(z->id, sizeof z->id, field(s, "id"));
        copy_str(z->name, sizeof z->name, field(s, "name"));
        copy_str(z->logo, sizeof z->logo, field(s, "logo"));
        copy_str(z->efi, sizeof z->efi, field(s, "efi"));
        bb_logo_normalize(z->logo, sizeof z->logo);
        const cJSON *c = field(s, "color");
        if (cJSON_IsNumber(c)) z->color = (uint32_t)c->valuedouble & 0xFFFFFF;
        else if (cJSON_IsString(c)) z->color = (uint32_t)strtoul(c->valuestring + (c->valuestring[0] == '#'), NULL, 16) & 0xFFFFFF;
        else z->color = 0x6E6A62;
        if (bb_id_valid(z->id) && z->name[0]) p->sys_n++;
    }
    p->hidden = cJSON_IsTrue(field(j, "hidden"));
    const cJSON *def = field(j, "default");
    p->default_os = 0;
    for (int k = 0; cJSON_IsString(def) && k < p->sys_n; k++)
        if (strcmp(p->sys[k].id, def->valuestring) == 0) p->default_os = k;
    const cJSON *e;
    cJSON_ArrayForEach(e, field(j, "queue"))
    {
        if (p->queue_n >= BB_QUEUE_MAX || !cJSON_IsString(e)) continue;
        for (int k = 0; k < p->sys_n; k++)
            if (strcmp(p->sys[k].id, e->valuestring) == 0) {
                p->queue[p->queue_n++] = k;
                break;
            }
    }
    cJSON_Delete(j);
    return p->sys_n > 0;
}

/* ------------------------------------------------------------ Loading */

static void take_over_0x(nvs_handle_t h, bb_t *bb)
{
    /* single-PC firmware 0.x: one PC, fixed list Windows, Omarchy, Bazzite */
    bb_pc_t *p = &bb->pc[0];
    bb_pc_defaults(p, "Gaming-PC", true);
    int8_t i8;
    if (nvs_get_i8(h, KEY_0X_DEFAULT, &i8) == ESP_OK && i8 >= 0 && i8 < 3) p->default_os = i8;
    int8_t list[BB_QUEUE_MAX];
    size_t len = sizeof list;
    if (nvs_get_blob(h, KEY_0X_QUEUE, list, &len) == ESP_OK) {
        for (size_t i = 0; i < len && i < BB_QUEUE_MAX; i++)
            if (list[i] >= 0 && list[i] < 3) p->queue[p->queue_n++] = list[i];
    }
    len = 6;
    if (nvs_get_blob(h, KEY_0X_MAC, p->mac, &len) == ESP_OK && len == 6) p->mac_set = true;
    len = sizeof p->ip;
    nvs_get_str(h, KEY_0X_IP, p->ip, &len);
    bb->pc_n = 1;
}

bool settings_load(bb_t *bb)
{
    memset(&g_device, 0, sizeof g_device);
    nvs_handle_t h = open_ns(NVS_READONLY);
    if (!h) {
        ESP_LOGW(TAG, "No settings yet");
        return false;
    }
    bb_settings_t *s = &bb->settings;
    uint8_t u8;
    uint16_t u16;
    if (read_u8(h, KEY_BRIGHTNESS, KEY_BRIGHTNESS_0X, &u8)) s->brightness = u8;
    if (nvs_get_u16(h, KEY_SCREENSAVER, &u16) == ESP_OK || nvs_get_u16(h, KEY_SCREENSAVER_0X, &u16) == ESP_OK)
        s->screensaver_s = u16;
    if (read_u8(h, KEY_COUNTDOWN, KEY_COUNTDOWN_0X, &u8)) s->countdown_s = u8;
    if (nvs_get_u8(h, "grubto", &u8) == ESP_OK) s->grub_timeout_s = u8;
    if (read_u8(h, KEY_LANGUAGE, KEY_LANGUAGE_0X, &u8)) s->language = u8;
    if (read_u8(h, KEY_SAVER_BRIGHTNESS, KEY_SAVER_BRIGHTNESS_0X, &u8)) s->screensaver_brightness = u8;
    if (nvs_get_u16(h, KEY_SCREEN_OFF, &u16) == ESP_OK) s->screen_off_s = u16;

    size_t len = sizeof g_device.ssid;
    nvs_get_str(h, "ssid", g_device.ssid, &len);
    len = sizeof g_device.password;
    nvs_get_str(h, "pass", g_device.password, &len);

    bool taken_over = false;
    uint8_t n = 0;
    if (nvs_get_u8(h, "pc_n", &n) == ESP_OK && n >= 1) {
        int k = 0;
        for (int i = 0; i < n && i < BB_PC_MAX; i++) {
            char key[16];
            snprintf(key, sizeof key, "pc%d", i);
            size_t l = 0;
            if (nvs_get_str(h, key, NULL, &l) != ESP_OK || l == 0) continue;
            char *t = malloc(l);
            if (!t) continue;
            if (nvs_get_str(h, key, t, &l) == ESP_OK && pc_from_json(&bb->pc[k], t)) k++;
            free(t);
        }
        if (k > 0) bb->pc_n = k;
    } else {
        int8_t i8;
        size_t l = 0;
        if (nvs_get_i8(h, KEY_0X_DEFAULT, &i8) == ESP_OK || nvs_get_blob(h, KEY_0X_MAC, NULL, &l) == ESP_OK ||
            nvs_get_blob(h, KEY_0X_QUEUE, NULL, &l) == ESP_OK) {
            take_over_0x(h, bb);
            taken_over = true;
        }
    }
    nvs_close(h);
    ESP_LOGI(TAG, "Loaded: %d PC(s), first %s with %d systems, Wi-Fi %s%s", bb->pc_n, bb->pc[0].name,
             bb->pc[0].sys_n, g_device.ssid[0] ? g_device.ssid : "-", taken_over ? " (taken over from 0.x)" : "");
    return taken_over;
}

/* ------------------------------------------------------------ Saving */

void settings_save(const bb_settings_t *s)
{
    nvs_handle_t h = open_ns(NVS_READWRITE);
    if (!h) return;
    nvs_set_u8(h, KEY_BRIGHTNESS, s->brightness);
    nvs_set_u16(h, KEY_SCREENSAVER, s->screensaver_s);
    nvs_set_u8(h, KEY_COUNTDOWN, s->countdown_s);
    nvs_set_u8(h, "grubto", s->grub_timeout_s);
    nvs_set_u8(h, KEY_LANGUAGE, s->language);
    nvs_set_u8(h, KEY_SAVER_BRIGHTNESS, s->screensaver_brightness);
    nvs_set_u16(h, KEY_SCREEN_OFF, s->screen_off_s);
    nvs_commit(h);
    nvs_close(h);
}

void settings_save_pc(const bb_t *bb, int i)
{
    if (i < 0 || i >= bb->pc_n) return;
    char *t = pc_to_json(bb, i);
    if (!t) return;
    nvs_handle_t h = open_ns(NVS_READWRITE);
    if (h) {
        char key[16];
        snprintf(key, sizeof key, "pc%d", i);
        if (nvs_set_str(h, key, t) != ESP_OK) ESP_LOGE(TAG, "%s not saved", key);
        uint8_t n = 0;
        if (nvs_get_u8(h, "pc_n", &n) != ESP_OK || n != bb->pc_n) nvs_set_u8(h, "pc_n", (uint8_t)bb->pc_n);
        nvs_commit(h);
        nvs_close(h);
    }
    cJSON_free(t);
}

void settings_save_pcs(const bb_t *bb)
{
    nvs_handle_t h = open_ns(NVS_READWRITE);
    if (!h) return;
    nvs_set_u8(h, "pc_n", (uint8_t)bb->pc_n);
    for (int i = bb->pc_n; i < BB_PC_MAX; i++) {
        char key[16];
        snprintf(key, sizeof key, "pc%d", i);
        nvs_erase_key(h, key);
    }
    nvs_commit(h);
    nvs_close(h);
    for (int i = 0; i < bb->pc_n; i++) settings_save_pc(bb, i);
}

void settings_save_wifi(void)
{
    nvs_handle_t h = open_ns(NVS_READWRITE);
    if (!h) return;
    nvs_set_str(h, "ssid", g_device.ssid);
    nvs_set_str(h, "pass", g_device.password);
    nvs_commit(h);
    nvs_close(h);
}
