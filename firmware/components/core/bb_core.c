/*
 * BootBox core, see bb_core.h. Rules (docs/en/README.md):
 *
 * - Every PC has up to 6 systems (table), a default system and its own queue.
 * - Tap while the PC is off: countdown, then Wake-on-LAN, GRUB gets the target.
 *   The queue stays untouched.
 * - Tap while the PC is running: the system goes to position 1 of the queue.
 * - Every other start (power button, restart, Wake-on-LAN from elsewhere): GRUB gets position 1 of the
 *   queue, or the default system if the queue is empty. The box never wakes a PC on its own.
 * - Position 1 only drops out when GRUB reports the start (or 30 s after fetching).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include "bb_core.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { SOURCE_DEFAULT = 0, SOURCE_TARGET, SOURCE_QUEUE };

/* ------------------------------------------------------------------ Templates */

/* Boot files: the usual paths after installation. Anyone who installed differently changes them in the web UI. */
static const bb_system_t TEMPLATES[] = {
    {"windows", "Windows", "windows", 0x0078D4, "/EFI/Microsoft/Boot/bootmgfw.efi"},
    {"ubuntu", "Ubuntu", "ubuntu", 0xE95420, "/EFI/ubuntu/shimx64.efi"},
    {"fedora", "Fedora", "fedora", 0x51A2DA, "/EFI/fedora/shimx64.efi"},
    {"debian", "Debian", "debian", 0xD70A53, "/EFI/debian/shimx64.efi"},
    {"arch", "Arch Linux", "arch", 0x1793D1, "/EFI/systemd/systemd-bootx64.efi"},
    {"mint", "Linux Mint", "mint", 0x87CF3E, "/EFI/ubuntu/shimx64.efi"},
    {"popos", "Pop!_OS", "popos", 0x48B9C7, "/EFI/systemd/systemd-bootx64.efi"},
    {"opensuse", "openSUSE", "opensuse", 0x73BA25, "/EFI/opensuse/shim.efi"},
    {"bazzite", "Bazzite", "bazzite", 0x8F6DF0, "/EFI/fedora/shimx64.efi"},
    {"steamos", "SteamOS", "steamos", 0x1A9FFF, "/EFI/steamos/steamcl.efi"},
    {"omarchy", "Omarchy", "omarchy", 0x9ECE6A, "/EFI/limine/limine_x64.efi"},
    {"nixos", "NixOS", "nixos", 0x7EBAE4, "/EFI/systemd/systemd-bootx64.efi"},
    {"manjaro", "Manjaro", "manjaro", 0x35BF5C, "/EFI/Manjaro/grubx64.efi"},
    {"endeavouros", "EndeavourOS", "endeavouros", 0x7F3FBF, "/EFI/systemd/systemd-bootx64.efi"},
    {"cachyos", "CachyOS", "cachyos", 0x00C2A8, "/EFI/limine/limine_x64.efi"},
    {"linux", "Linux", "linux", 0xD9C07E, "/EFI/BOOT/BOOTX64.EFI"},
};
#define N_TEMPLATES ((int)(sizeof TEMPLATES / sizeof TEMPLATES[0]))

int bb_template_count(void) { return N_TEMPLATES; }
const bb_system_t *bb_template(int i) { return i >= 0 && i < N_TEMPLATES ? &TEMPLATES[i] : NULL; }

const bb_system_t *bb_template_find(const char *k)
{
    if (!k) return NULL;
    for (int i = 0; i < N_TEMPLATES; i++)
        if (strcmp(TEMPLATES[i].id, k) == 0 || strcmp(TEMPLATES[i].logo, k) == 0) return &TEMPLATES[i];
    return NULL;
}

/* ------------------------------------------------------------------ Legacy names from 0.x (read only) */

/* Request keys of the HTTP API and the MCP tools: English name, 0.x (German) name. Read only: requests may
   still use the old key, responses never contain it. */
static const char *const LEGACY_KEYS[][2] = {
    {"immediate", "sofort"},
    {"queue", "liste"},
    {"position", "platz"},
    {"systems", "systeme"},
    {"id", "kennung"},
    {"color", "farbe"},
    {"default", "standard"},
    {"hidden", "ausgeblendet"},
    {"brightness", "helligkeit"},
    {"screensaver_s", "display_aus_s"},
    {"screensaver_brightness", "schoner_hell"},
    {"countdown_s", "wartezeit_s"},
    {"language", "sprache"},
    {"password", "passwort"},
    {"kind", "art"},
    {"seconds", "sekunden"},
    {"from", "von"},
    {"to", "nach"},
};

/* Uploaded logos were called "eigen<N>" in 0.x */
#define LEGACY_LOGO_CUSTOM "eigen"

const char *bb_legacy_key(const char *key)
{
    if (!key) return NULL;
    for (size_t i = 0; i < sizeof LEGACY_KEYS / sizeof LEGACY_KEYS[0]; i++)
        if (strcmp(LEGACY_KEYS[i][0], key) == 0) return LEGACY_KEYS[i][1];
    return NULL;
}

/* ------------------------------------------------------------------ Helpers */

const char *bb_tx(const bb_t *bb, const char *de, const char *en)
{
    return bb && bb->settings.language == BB_LANG_EN ? en : de;
}
#define TX(de, en) bb_tx(bb, de, en)

static void copy(char *dst, size_t n, const char *src)
{
    if (!n) return;
    size_t l = 0;
    while (src && l < n - 1 && src[l]) l++;
    /* cut off: no half UTF-8 characters at the end */
    if (src && src[l])
        while (l > 0 && ((unsigned char)src[l] & 0xC0) == 0x80) l--;
    if (src) memcpy(dst, src, l);
    dst[l] = 0;
}

bool bb_id_valid(const char *k)
{
    if (!k || !k[0] || strlen(k) >= BB_ID_LEN) return false;
    for (const char *p = k; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

bool bb_pc_valid(const bb_t *bb, int pc) { return bb && pc >= 0 && pc < bb->pc_n; }

bool bb_os_valid(const bb_t *bb, int pc, bb_os_t os)
{
    return bb_pc_valid(bb, pc) && os >= 0 && os < bb->pc[pc].sys_n;
}

const char *bb_os_name(const bb_t *bb, int pc, bb_os_t os) { return bb_os_valid(bb, pc, os) ? bb->pc[pc].sys[os].name : "-"; }
const char *bb_os_id(const bb_t *bb, int pc, bb_os_t os)
{
    return bb_os_valid(bb, pc, os) ? bb->pc[pc].sys[os].id : "";
}
const char *bb_pc_name(const bb_t *bb, int pc) { return bb_pc_valid(bb, pc) ? bb->pc[pc].name : "-"; }

bb_os_t bb_os_from_id(const bb_t *bb, int pc, const char *k)
{
    if (!k || !bb_pc_valid(bb, pc)) return BB_OS_NONE;
    const bb_pc_t *p = &bb->pc[pc];
    for (int i = 0; i < p->sys_n; i++)
        if (strcmp(k, p->sys[i].id) == 0) return i;
    return BB_OS_NONE;
}

void bb_mac_text(const uint8_t m[6], char out[18])
{
    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
}

bool bb_mac_parse(const char *t, uint8_t mac[6])
{
    unsigned v[6];
    char rest;
    if (!t) return false;
    if (sscanf(t, "%2x:%2x:%2x:%2x:%2x:%2x%c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &rest) != 6 &&
        sscanf(t, "%2x-%2x-%2x-%2x-%2x-%2x%c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &rest) != 6)
        return false;
    for (int i = 0; i < 6; i++) mac[i] = (uint8_t)v[i];
    return true;
}

const char *bb_err_text(const bb_t *bb, bb_err_t e)
{
    switch (e) {
    case BB_OK: return "ok";
    case BB_ERR_ID:
        return TX("Kennung leer, ungültig (a-z, 0-9, _ und -) oder doppelt",
                  "ID empty, invalid (a-z, 0-9, _ and -) or used twice");
    case BB_ERR_FULL: return TX("Grenze erreicht", "Limit reached");
    case BB_ERR_BUSY: return TX("Der PC startet gerade", "The PC is starting right now");
    default: return TX("Ungültige Werte", "Invalid values");
    }
}

/* ------------------------------------------------------------------ Logos */

/* Slot number after prefix, -1 unless the rest is a plain decimal number */
static int slot_after(const char *logo, const char *prefix)
{
    size_t l = strlen(prefix);
    if (!logo || strncmp(logo, prefix, l) != 0) return -1;
    const char *p = logo + l;
    if (!*p || strlen(p) > 4) return -1;
    int n = 0;
    for (; *p; p++) {
        if (*p < '0' || *p > '9') return -1;
        n = n * 10 + (*p - '0');
    }
    return n;
}

bool bb_logo_is_custom(const char *logo)
{
    /* by prefix, as in 0.x: such a logo never gets a GRUB theme class */
    return logo && (strncmp(logo, BB_LOGO_CUSTOM, strlen(BB_LOGO_CUSTOM)) == 0 ||
                    strncmp(logo, LEGACY_LOGO_CUSTOM, strlen(LEGACY_LOGO_CUSTOM)) == 0);
}

int bb_logo_custom_slot(const char *logo)
{
    int n = slot_after(logo, BB_LOGO_CUSTOM);
    return n >= 0 ? n : slot_after(logo, LEGACY_LOGO_CUSTOM);
}

void bb_logo_normalize(char *logo, size_t n)
{
    if (slot_after(logo, LEGACY_LOGO_CUSTOM) < 0) return;
    /* the digits stay, only the prefix changes */
    const char *digits = logo + strlen(LEGACY_LOGO_CUSTOM);
    size_t lp = strlen(BB_LOGO_CUSTOM), ld = strlen(digits);
    if (lp + ld + 1 > n) return;
    memmove(logo + lp, digits, ld + 1);
    memcpy(logo, BB_LOGO_CUSTOM, lp);
}

/* ------------------------------------------------------------------ Log */

void bb_log(bb_t *bb, const char *fmt, ...)
{
    bb_log_entry_t *e = &bb->log[bb->log_n % BB_LOG_MAX];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->text, sizeof e->text, fmt, ap);
    va_end(ap);
    e->time_ms = bb->now_ms;
    e->unix_s = bb->unix_s;
    bb->log_n++;
    if (bb->hooks.log) bb->hooks.log(bb->hooks.ctx, e->text);
}

int bb_log_count(const bb_t *bb) { return bb->log_n < BB_LOG_MAX ? bb->log_n : BB_LOG_MAX; }

const bb_log_entry_t *bb_log_get(const bb_t *bb, int i)
{
    if (i < 0 || i >= bb_log_count(bb)) return NULL;
    return &bb->log[(bb->log_n - 1 - i) % BB_LOG_MAX];
}

/* ------------------------------------------------------------------ Setup */

void bb_default_settings(bb_settings_t *s)
{
    memset(s, 0, sizeof *s);
    s->brightness = 70;
    s->screensaver_s = 60;
    s->countdown_s = 2;
    s->grub_timeout_s = 1;
    s->language = BB_LANG_DE;
    s->screensaver_brightness = 10;
    s->screen_off_s = 20;
}

static void check_settings(bb_settings_t *s)
{
    if (s->brightness < 5) s->brightness = 5;
    if (s->brightness > 100) s->brightness = 100;
    if (s->countdown_s > 30) s->countdown_s = 30;
    if (s->grub_timeout_s > 30) s->grub_timeout_s = 30;
    if (s->screensaver_s > 3600) s->screensaver_s = 3600;
    if (s->language > BB_LANG_EN) s->language = BB_LANG_DE;
    if (s->screensaver_brightness > 100) s->screensaver_brightness = 100;
    if (s->screen_off_s > 3600) s->screen_off_s = 3600;
}

void bb_pc_defaults(bb_pc_t *pc, const char *name, bool legacy)
{
    memset(pc, 0, sizeof *pc);
    copy(pc->name, sizeof pc->name, name && name[0] ? name : "PC");
    const char *legacy_list[] = {"windows", "omarchy", "bazzite"};
    int n = legacy ? 3 : 1;
    for (int i = 0; i < n; i++) pc->sys[i] = *bb_template_find(legacy_list[i]);
    pc->sys_n = n;
    pc->default_os = 0;
}

void bb_pc_runtime_init(bb_t *bb, int i)
{
    bb_pc_t *p = &bb->pc[i];
    p->phase = BB_PHASE_IDLE;
    p->target = BB_OS_NONE;
    p->running = BB_OS_NONE;
    p->fetched = BB_OS_NONE;
    p->fetched_pending = false;
    p->fetched_source = SOURCE_DEFAULT;
    p->power = BB_POWER_UNKNOWN;
    p->power_since_ms = bb->now_ms;
    p->phase_since_ms = bb->now_ms;
    p->result = BB_RESULT_NONE;
    p->grub_seen = false;
    /* check stored values */
    if (p->sys_n < 0 || p->sys_n > BB_SYSTEMS_MAX) p->sys_n = 0;
    if (p->sys_n == 0) {
        p->sys[0] = *bb_template_find("windows");
        p->sys_n = 1;
    }
    for (int j = 0; j < p->sys_n; j++) bb_logo_normalize(p->sys[j].logo, sizeof p->sys[j].logo);
    if (p->default_os < 0 || p->default_os >= p->sys_n) p->default_os = 0;
    int k = 0;
    for (int j = 0; j < p->queue_n && j < BB_QUEUE_MAX; j++)
        if (p->queue[j] >= 0 && p->queue[j] < p->sys_n) p->queue[k++] = p->queue[j];
    p->queue_n = k;
}

void bb_core_init(bb_t *bb, const bb_settings_t *s, const bb_hooks_t *h, uint32_t now_ms)
{
    memset(bb, 0, sizeof *bb);
    if (s) bb->settings = *s; else bb_default_settings(&bb->settings);
    check_settings(&bb->settings);
    if (h) bb->hooks = *h;
    bb->now_ms = now_ms;
    bb->learning = -1;
    bb->pc_n = 1;
    bb_pc_defaults(&bb->pc[0], "PC", false);
    bb_pc_runtime_init(bb, 0);
}

void bb_set_time(bb_t *bb, uint32_t now_ms, int64_t unix_s)
{
    bb->now_ms = now_ms;
    bb->unix_s = unix_s;
}

static void changed(bb_t *bb)
{
    if (bb->hooks.changed) bb->hooks.changed(bb->hooks.ctx);
}

static void save_pc(bb_t *bb, int pc)
{
    if (bb->hooks.save_pc) bb->hooks.save_pc(bb->hooks.ctx, pc);
}

static void set_phase(bb_t *bb, int pc, bb_phase_t ph)
{
    bb->pc[pc].phase = ph;
    bb->pc[pc].phase_since_ms = bb->now_ms;
}

static void set_result(bb_pc_t *p, bb_result_t r)
{
    p->result = r;
    p->result_seq++;
}

static void start_waking(bb_t *bb, int pc)
{
    bb_pc_t *p = &bb->pc[pc];
    set_phase(bb, pc, BB_PHASE_WAKING);
    bb_log(bb, TX("Wecke %s für %s", "Waking %s for %s"), p->name, bb_os_name(bb, pc, p->target));
    if (bb->hooks.wake) bb->hooks.wake(bb->hooks.ctx, pc);
}

static void queue_drop_head(bb_t *bb, int pc)
{
    bb_pc_t *p = &bb->pc[pc];
    if (p->queue_n <= 0) return;
    memmove(&p->queue[0], &p->queue[1], (size_t)(p->queue_n - 1) * sizeof p->queue[0]);
    p->queue_n--;
    save_pc(bb, pc);
}

static void tick_pc(bb_t *bb, int pc)
{
    bb_pc_t *p = &bb->pc[pc];
    uint32_t in_phase = bb->now_ms - p->phase_since_ms;
    switch (p->phase) {
    case BB_PHASE_COUNTDOWN:
        if ((int32_t)(bb->now_ms - p->countdown_end_ms) >= 0) start_waking(bb, pc);
        changed(bb); /* seconds are counting */
        break;
    case BB_PHASE_WAKING:
        if (in_phase > BB_WAKE_TIMEOUT_MS) {
            bb_log(bb, TX("%s hat sich nicht gemeldet", "%s did not respond"), p->name);
            set_result(p, BB_RESULT_NO_ANSWER);
            set_phase(bb, pc, BB_PHASE_IDLE);
            p->target = BB_OS_NONE;
            changed(bb);
        }
        break;
    case BB_PHASE_FETCHED:
    case BB_PHASE_IDLE:
        if (p->fetched_pending && bb->now_ms - p->fetched_ms > BB_FETCHED_TIMEOUT_MS) {
            /* GRUB fetched, the report got lost: the fetched system starts (GRUB timeout 1 s) */
            bb_log(bb, TX("Keine Rückmeldung von GRUB, nehme %s an", "No report from GRUB, assuming %s"),
                   bb_os_name(bb, pc, p->fetched));
            bb_booted(bb, pc, p->fetched);
        } else if (p->phase == BB_PHASE_FETCHED && in_phase > BB_FETCHED_TIMEOUT_MS) {
            set_phase(bb, pc, BB_PHASE_IDLE);
            changed(bb);
        }
        break;
    }
}

void bb_tick(bb_t *bb, uint32_t now_ms)
{
    bb->now_ms = now_ms;
    for (int i = 0; i < bb->pc_n; i++) tick_pc(bb, i);
}

/* ------------------------------------------------------------------ Operation */

bb_choice_t bb_choose(bb_t *bb, int pc, bb_os_t os, bool immediate)
{
    if (!bb_os_valid(bb, pc, os)) return BB_CHOICE_INVALID;
    bb_pc_t *p = &bb->pc[pc];
    if (p->phase == BB_PHASE_WAKING || p->phase == BB_PHASE_FETCHED) return BB_CHOICE_BUSY;

    if (p->power == BB_POWER_ON && p->phase != BB_PHASE_COUNTDOWN) {
        /* PC is running: the box cannot restart it, so at the next start */
        if (p->queue_n > 0 && p->queue[0] == os) return BB_CHOICE_QUEUED;
        if (!bb_queue_insert(bb, pc, 0, os)) return BB_CHOICE_FULL;
        return BB_CHOICE_QUEUED;
    }

    p->target = os;
    p->countdown_end_ms = bb->now_ms + (immediate ? 0u : (uint32_t)bb->settings.countdown_s * 1000u);
    set_phase(bb, pc, BB_PHASE_COUNTDOWN);
    bb_log(bb, TX("%s: %s gewählt", "%s: %s chosen"), p->name, bb_os_name(bb, pc, os));
    if (immediate || bb->settings.countdown_s == 0) start_waking(bb, pc);
    changed(bb);
    return BB_CHOICE_COUNTDOWN;
}

void bb_cancel(bb_t *bb, int pc)
{
    if (!bb_pc_valid(bb, pc)) return;
    bb_pc_t *p = &bb->pc[pc];
    if (p->phase == BB_PHASE_IDLE) return;
    bb_log(bb, TX("Abgebrochen (%s)", "Cancelled (%s)"), bb_os_name(bb, pc, p->target));
    set_result(p, BB_RESULT_CANCELLED);
    set_phase(bb, pc, BB_PHASE_IDLE);
    p->target = BB_OS_NONE;
    changed(bb);
}

const char *bb_choice_id(bb_choice_t c)
{
    switch (c) {
    case BB_CHOICE_COUNTDOWN: return "countdown";
    case BB_CHOICE_QUEUED: return "queued";
    case BB_CHOICE_BUSY: return "busy";
    case BB_CHOICE_FULL: return "full";
    default: return "invalid";
    }
}

bool bb_queue_insert(bb_t *bb, int pc, int idx, bb_os_t os)
{
    if (!bb_os_valid(bb, pc, os)) return false;
    bb_pc_t *p = &bb->pc[pc];
    if (p->queue_n >= BB_QUEUE_MAX) return false;
    if (idx < 0 || idx > p->queue_n) idx = p->queue_n;
    memmove(&p->queue[idx + 1], &p->queue[idx], (size_t)(p->queue_n - idx) * sizeof p->queue[0]);
    p->queue[idx] = os;
    p->queue_n++;
    bb_log(bb, TX("Warteschlange: %s auf Platz %d", "Queue: %s at position %d"), bb_os_name(bb, pc, os), idx + 1);
    save_pc(bb, pc);
    changed(bb);
    return true;
}

bool bb_queue_append(bb_t *bb, int pc, bb_os_t os) { return bb_queue_insert(bb, pc, BB_QUEUE_MAX, os); }

void bb_queue_remove(bb_t *bb, int pc, int idx)
{
    if (!bb_pc_valid(bb, pc)) return;
    bb_pc_t *p = &bb->pc[pc];
    if (idx < 0 || idx >= p->queue_n) return;
    bb_log(bb, TX("Warteschlange: %s von Platz %d entfernt", "Queue: %s removed from position %d"),
           bb_os_name(bb, pc, p->queue[idx]), idx + 1);
    memmove(&p->queue[idx], &p->queue[idx + 1], (size_t)(p->queue_n - idx - 1) * sizeof p->queue[0]);
    p->queue_n--;
    save_pc(bb, pc);
    changed(bb);
}

void bb_queue_move(bb_t *bb, int pc, int from, int to)
{
    if (!bb_pc_valid(bb, pc)) return;
    bb_pc_t *p = &bb->pc[pc];
    if (from < 0 || from >= p->queue_n || to < 0 || to >= p->queue_n || from == to) return;
    bb_os_t os = p->queue[from];
    if (from < to) memmove(&p->queue[from], &p->queue[from + 1], (size_t)(to - from) * sizeof os);
    else memmove(&p->queue[to + 1], &p->queue[to], (size_t)(from - to) * sizeof os);
    p->queue[to] = os;
    save_pc(bb, pc);
    changed(bb);
}

void bb_queue_clear(bb_t *bb, int pc)
{
    if (!bb_pc_valid(bb, pc) || bb->pc[pc].queue_n == 0) return;
    bb->pc[pc].queue_n = 0;
    bb_log(bb, TX("Warteschlange geleert", "Queue cleared"));
    save_pc(bb, pc);
    changed(bb);
}

void bb_queue_set(bb_t *bb, int pc, const bb_os_t *list, int n)
{
    if (!bb_pc_valid(bb, pc)) return;
    bb_pc_t *p = &bb->pc[pc];
    int k = 0;
    for (int i = 0; i < n && k < BB_QUEUE_MAX; i++)
        if (bb_os_valid(bb, pc, list[i])) p->queue[k++] = list[i];
    p->queue_n = k;
    save_pc(bb, pc);
    changed(bb);
}

void bb_set_settings(bb_t *bb, const bb_settings_t *s)
{
    bb->settings = *s;
    check_settings(&bb->settings);
    if (bb->hooks.save_settings) bb->hooks.save_settings(bb->hooks.ctx);
    changed(bb);
}

/* ------------------------------------------------------------------ PCs and systems */

static bb_os_t remap(const bb_pc_t *old_pc, bb_os_t os, const bb_system_t *sys, int n)
{
    if (os < 0 || os >= old_pc->sys_n) return BB_OS_NONE;
    for (int i = 0; i < n; i++)
        if (strcmp(sys[i].id, old_pc->sys[os].id) == 0) return i;
    return BB_OS_NONE;
}

bb_err_t bb_set_systems(bb_t *bb, int pc, const bb_system_t *sys, int n, bb_os_t default_os)
{
    if (!bb_pc_valid(bb, pc) || !sys || n < 1) return BB_ERR_INVALID;
    if (n > BB_SYSTEMS_MAX) return BB_ERR_FULL;
    for (int i = 0; i < n; i++) {
        if (!bb_id_valid(sys[i].id)) return BB_ERR_ID;
        if (!sys[i].name[0]) return BB_ERR_INVALID;
        for (int j = 0; j < i; j++)
            if (strcmp(sys[i].id, sys[j].id) == 0) return BB_ERR_ID;
    }
    if (default_os < 0 || default_os >= n) return BB_ERR_INVALID;
    bb_pc_t *p = &bb->pc[pc];
    if (p->phase == BB_PHASE_WAKING || p->phase == BB_PHASE_FETCHED) return BB_ERR_BUSY;

    bb_pc_t old = *p;
    bb_system_t fresh[BB_SYSTEMS_MAX];
    for (int i = 0; i < n; i++) {
        fresh[i] = sys[i];
        fresh[i].id[BB_ID_LEN - 1] = 0;
        fresh[i].name[BB_NAME_LEN - 1] = 0;
        fresh[i].logo[BB_LOGO_LEN - 1] = 0;
        fresh[i].efi[BB_EFI_LEN - 1] = 0;
        fresh[i].color &= 0xFFFFFF;
        bb_logo_normalize(fresh[i].logo, sizeof fresh[i].logo);
    }
    int k = 0;
    for (int i = 0; i < old.queue_n; i++) {
        bb_os_t o = remap(&old, old.queue[i], fresh, n);
        if (o != BB_OS_NONE) p->queue[k++] = o;
    }
    p->queue_n = k;
    if (p->phase == BB_PHASE_COUNTDOWN) {
        p->target = remap(&old, old.target, fresh, n);
        if (p->target == BB_OS_NONE) set_phase(bb, pc, BB_PHASE_IDLE);
    } else {
        p->target = remap(&old, old.target, fresh, n);
    }
    p->running = remap(&old, old.running, fresh, n);
    p->fetched = remap(&old, old.fetched, fresh, n);
    if (p->fetched == BB_OS_NONE) p->fetched_pending = false;
    memcpy(p->sys, fresh, sizeof fresh[0] * (size_t)n);
    p->sys_n = n;
    p->default_os = default_os;
    bb_log(bb, TX("%s: %d Systeme, Standard %s", "%s: %d systems, default %s"), p->name, n, p->sys[default_os].name);
    save_pc(bb, pc);
    changed(bb);
    return BB_OK;
}

bb_err_t bb_pc_set_data(bb_t *bb, int pc, const char *name, const uint8_t *mac, const char *ip)
{
    if (!bb_pc_valid(bb, pc)) return BB_ERR_INVALID;
    bb_pc_t *p = &bb->pc[pc];
    if (name) {
        if (!name[0]) return BB_ERR_INVALID;
        copy(p->name, sizeof p->name, name);
    }
    if (mac) {
        static const uint8_t zero[6] = {0};
        p->mac_set = memcmp(mac, zero, 6) != 0;
        memcpy(p->mac, mac, 6);
        for (int i = 0; i < bb->pc_n; i++) /* a MAC belongs to exactly one PC */
            if (i != pc && bb->pc[i].mac_set && memcmp(bb->pc[i].mac, mac, 6) == 0) {
                bb->pc[i].mac_set = false;
                save_pc(bb, i);
            }
    }
    if (ip) {
        if (strcmp(p->ip, ip) != 0) p->power = BB_POWER_UNKNOWN;
        copy(p->ip, sizeof p->ip, ip);
    }
    save_pc(bb, pc);
    changed(bb);
    return BB_OK;
}

int bb_pc_add(bb_t *bb, const char *name)
{
    if (bb->pc_n >= BB_PC_MAX) return -1;
    int i = bb->pc_n++;
    bb_pc_defaults(&bb->pc[i], name, false);
    bb_pc_runtime_init(bb, i);
    bb_log(bb, TX("PC %s angelegt", "PC %s added"), bb->pc[i].name);
    save_pc(bb, i);
    if (bb->hooks.save_pcs) bb->hooks.save_pcs(bb->hooks.ctx);
    changed(bb);
    return i;
}

bb_err_t bb_pc_remove(bb_t *bb, int pc)
{
    if (!bb_pc_valid(bb, pc) || bb->pc_n <= 1) return BB_ERR_INVALID;
    bb_pc_t *p = &bb->pc[pc];
    if (p->phase == BB_PHASE_WAKING || p->phase == BB_PHASE_FETCHED) return BB_ERR_BUSY;
    bb_log(bb, TX("PC %s entfernt", "PC %s removed"), p->name);
    memmove(&bb->pc[pc], &bb->pc[pc + 1], (size_t)(bb->pc_n - pc - 1) * sizeof bb->pc[0]);
    bb->pc_n--;
    if (bb->learning == pc) bb->learning = -1;
    else if (bb->learning > pc) bb->learning--;
    for (int i = pc; i < bb->pc_n; i++) save_pc(bb, i);
    if (bb->hooks.save_pcs) bb->hooks.save_pcs(bb->hooks.ctx);
    changed(bb);
    return BB_OK;
}

bb_err_t bb_pc_hide(bb_t *bb, int pc, bool hide)
{
    if (!bb_pc_valid(bb, pc)) return BB_ERR_INVALID;
    bb_pc_t *p = &bb->pc[pc];
    if (p->hidden == hide) return BB_OK;
    if (hide) {
        int visible = 0;
        for (int i = 0; i < bb->pc_n; i++)
            if (i != pc && !bb->pc[i].hidden) visible++;
        if (visible == 0) return BB_ERR_INVALID; /* one stays on the display */
    }
    p->hidden = hide;
    bb_log(bb, hide ? TX("%s ausgeblendet", "%s hidden") : TX("%s eingeblendet", "%s shown"), p->name);
    save_pc(bb, pc);
    changed(bb);
    return BB_OK;
}

int bb_pcs_visible(const bb_t *bb)
{
    int n = 0;
    for (int i = 0; i < bb->pc_n; i++)
        if (!bb->pc[i].hidden) n++;
    return n ? n : bb->pc_n;
}

bool bb_pc_visible(const bb_t *bb, int pc)
{
    if (!bb_pc_valid(bb, pc)) return false;
    if (!bb->pc[pc].hidden) return true;
    for (int i = 0; i < bb->pc_n; i++)
        if (!bb->pc[i].hidden) return false;
    return true; /* all hidden: then show all */
}

int bb_first_visible(const bb_t *bb)
{
    for (int i = 0; i < bb->pc_n; i++)
        if (bb_pc_visible(bb, i)) return i;
    return 0;
}

void bb_learn(bb_t *bb, int pc)
{
    bb->learning = bb_pc_valid(bb, pc) ? pc : -1;
    if (bb->learning >= 0)
        bb_log(bb, TX("%s: warte auf den ersten Start mit GRUB", "%s: waiting for the first start with GRUB"),
               bb->pc[pc].name);
    changed(bb);
}

/* ------------------------------------------------------------------ GRUB side */

int bb_pc_find(bb_t *bb, const uint8_t *mac, const char *ip)
{
    if (mac) {
        for (int i = 0; i < bb->pc_n; i++)
            if (bb->pc[i].mac_set && memcmp(bb->pc[i].mac, mac, 6) == 0) return i;
        if (bb->learning >= 0 && bb->learning < bb->pc_n) {
            int i = bb->learning;
            char t[18];
            bb_mac_text(mac, t);
            bb_log(bb, TX("%s: MAC %s gelernt", "%s: learned MAC %s"), bb->pc[i].name, t);
            bb->learning = -1;
            bb_pc_set_data(bb, i, NULL, mac, ip && ip[0] ? ip : NULL);
            return i;
        }
    }
    if (ip && ip[0])
        for (int i = 0; i < bb->pc_n; i++)
            if (bb->pc[i].ip[0] && strcmp(bb->pc[i].ip, ip) == 0) return i;
    /* A single PC answers for everyone (as the box did before 1.0); with several only one without a MAC */
    if (bb->pc_n == 1) return 0;
    int without = -1, n_without = 0;
    for (int i = 0; i < bb->pc_n; i++)
        if (!bb->pc[i].mac_set) {
            without = i;
            n_without++;
        }
    return n_without == 1 ? without : -1;
}

static bb_os_t next_os(const bb_t *bb, int pc, int *source)
{
    const bb_pc_t *p = &bb->pc[pc];
    int q = SOURCE_DEFAULT;
    bb_os_t os = p->default_os;
    if (p->phase != BB_PHASE_IDLE && p->target >= 0 && p->target < p->sys_n) {
        q = SOURCE_TARGET;
        os = p->target;
    } else if (p->queue_n > 0) {
        q = SOURCE_QUEUE;
        os = p->queue[0];
    }
    if (source) *source = q;
    return os;
}

bb_os_t bb_next_os(const bb_t *bb, int pc) { return bb_pc_valid(bb, pc) ? next_os(bb, pc, NULL) : BB_OS_NONE; }

/* Text of GET /boot.cfg: part of the GRUB interface, unchanged since 0.9 so installed boot loaders keep working
   (GRUB sources it and reads bootbox_os, default and timeout). */
static size_t cfg_text(const bb_t *bb, const char *id, char *buf, size_t n)
{
    int len = snprintf(buf, n,
                       "# BootBox\n"
                       "set bootbox_os=%s\n"
                       "set default=%s\n"
                       "set timeout=%u\n",
                       id, id, (unsigned)bb->settings.grub_timeout_s);
    return len < 0 ? 0 : ((size_t)len >= n ? n - 1 : (size_t)len);
}

size_t bb_boot_cfg(bb_t *bb, int pc, char *buf, size_t n)
{
    if (!bb_pc_valid(bb, pc)) {
        /* foreign device: consume nothing, change no run */
        bb_log(bb, TX("Unbekannter PC fragt, bekommt %s", "Unknown PC asks, gets %s"),
               bb_os_name(bb, 0, bb->pc[0].default_os));
        return cfg_text(bb, bb_os_id(bb, 0, bb->pc[0].default_os), buf, n);
    }
    bb_pc_t *p = &bb->pc[pc];
    int q;
    bb_os_t os = next_os(bb, pc, &q);
    p->fetched = os;
    p->fetched_ms = bb->now_ms;
    p->running = BB_OS_NONE; /* new start */
    p->fetched_pending = true;
    p->fetched_source = q;
    p->grub_ms = bb->now_ms;
    p->grub_seen = true;
    if (p->phase == BB_PHASE_COUNTDOWN) {
        /* the PC starts on its own while the countdown runs: the target counts, no more waking */
        p->target = os;
    }
    if (q != SOURCE_DEFAULT || p->phase != BB_PHASE_IDLE) {
        if (p->target < 0 || p->target >= p->sys_n) p->target = os;
        set_phase(bb, pc, BB_PHASE_FETCHED);
    }
    bb_log(bb, TX("%s: GRUB hat %s abgeholt", "%s: GRUB fetched %s"), p->name, bb_os_name(bb, pc, os));
    changed(bb);
    return cfg_text(bb, bb_os_id(bb, pc, os), buf, n);
}

void bb_booted(bb_t *bb, int pc, bb_os_t os)
{
    if (!bb_os_valid(bb, pc, os)) return;
    bb_pc_t *p = &bb->pc[pc];
    if (os == p->fetched && p->fetched_source == SOURCE_QUEUE && p->queue_n > 0 && p->queue[0] == os)
        queue_drop_head(bb, pc);
    p->fetched_pending = false;
    p->running = os;
    p->target = os; /* stays for the "starting" display, phase is IDLE */
    p->grub_ms = bb->now_ms;
    p->grub_seen = true;
    set_result(p, BB_RESULT_STARTED);
    p->fetched_source = SOURCE_DEFAULT;
    set_phase(bb, pc, BB_PHASE_IDLE);
    bb_log(bb, TX("%s startet %s", "%s starts %s"), p->name, bb_os_name(bb, pc, os));
    bb_pc_seen(bb, pc, true); /* GRUB reported, so the PC is on */
    changed(bb);
}

/* Appends to buf without writing past n. */
static size_t append(char *buf, size_t n, size_t pos, const char *fmt, ...)
{
    if (pos >= n) return pos;
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(buf + pos, n - pos, fmt, ap);
    va_end(ap);
    if (k < 0) return pos;
    pos += (size_t)k;
    return pos >= n ? n - 1 : pos;
}

/* Name for the GRUB menu text: quotes, backslash and dollar sign are dropped */
static void grub_text(char *dst, size_t n, const char *src)
{
    size_t k = 0;
    for (; *src && k + 1 < n; src++)
        if (*src != '"' && *src != '\\' && *src != '$' && (unsigned char)*src >= 0x20) dst[k++] = *src;
    dst[k] = 0;
}

static bool path_valid(const char *p)
{
    if (!p || p[0] != '/') return false;
    for (; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '/' ||
              *p == '_' || *p == '-' || *p == '.'))
            return false;
    return true;
}

/* Class for the icon in the GRUB theme: only a-z 0-9 _ - (otherwise none) */
static bool class_valid(const char *k)
{
    if (!k || !k[0]) return false;
    for (; *k; k++)
        if (!((*k >= 'a' && *k <= 'z') || (*k >= '0' && *k <= '9') || *k == '_' || *k == '-')) return false;
    return true;
}

/* First letter or digit of the name for the letter tile, 0 = none */
static char first_letter(const char *name)
{
    for (; name && *name; name++) {
        char c = *name;
        if (c >= 'A' && c <= 'Z') return (char)(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return c;
    }
    return 0;
}

/* grub.cfg per PC. With the BootBox GRUB (theme in the memdisk): splash with the logo, no text; the menu with
   system tiles only shows when the box does not answer or a key is pressed. With another GRUB the theme is
   missing and the text menu stays.

   Part of the GRUB interface, unchanged since 0.9 so installed boot loaders keep working: the variable names
   bootbox, bootbox_os, bootbox_thema and bootbox_stumm, the function bootbox_melden, the URLs boot.cfg and
   gebootet/<id>, the classes buchstabe_<c> and the memdisk file names (theme-<lang>.txt, keine-antwort-<lang>.txt,
   worksans-N.pf2, worksans-halbfett-N.pf2, mono-18.pf2, splash.png, icons). Only "#" comment lines and the texts
   inside echo "..." may change. */
size_t bb_grub_cfg(const bb_t *bb, int pc, const char *box, char *buf, size_t n)
{
    if (!bb_pc_valid(bb, pc)) return 0;
    const bb_pc_t *p = &bb->pc[pc];
    const char *def = p->sys[p->default_os].id;
    const char *lang = bb->settings.language == BB_LANG_EN ? "en" : "de";
    size_t q = 0;
    q = append(buf, n, q,
               "# BootBox: grub.cfg for %s\n"
               "# Fetches the choice from the BootBox over HTTP. If the box cannot be reached, %s starts after %d s.\n"
               "# Before starting, GRUB tells the box what it starts. With the BootBox GRUB it only shows the logo;\n"
               "# the menu appears when the box does not answer or a key is pressed. Guide: docs/en/grub.md\n\n"
               "set bootbox=%s\n"
               "set default=%s\n"
               "set timeout=%d\n"
               "set timeout_style=menu\n"
               "set bootbox_os=\"\"\n"
               "set bootbox_thema=(memdisk)/bootbox\n\n"
               "insmod part_gpt\ninsmod fat\ninsmod chain\ninsmod efinet\ninsmod http\n\n"
               "# Splash: only with the theme of the BootBox GRUB, text stays on the serial console\n"
               "if [ -f ${bootbox_thema}/theme-%s.txt ]; then\n"
               "    insmod efi_gop\n    insmod gfxterm\n    insmod gfxterm_background\n    insmod gfxmenu\n    insmod png\n"
               "    loadfont ${bootbox_thema}/mono-18.pf2\n"
               "    for s in 18 22 30; do\n"
               "        loadfont ${bootbox_thema}/worksans-$s.pf2\n"
               "        loadfont ${bootbox_thema}/worksans-halbfett-$s.pf2\n"
               "    done\n"
               "    set gfxmode=1920x1080,auto\n"
               "    set gfxterm_font=\"DejaVu Sans Mono Regular 18\"\n"
               "    set bootbox_stumm=1\n"
               "    if terminal_output --append gfxterm; then\n"
               "        terminal_output --remove console\n"
               "        background_image -m center ${bootbox_thema}/splash.png\n"
               "        set theme=${bootbox_thema}/theme-%s.txt\n"
               "    fi\n"
               "fi\n\n"
               "echo \"BootBox: asking ${bootbox} ...\"\n"
               "if net_bootp; then\n"
               "    source (http,${bootbox})/boot.cfg?mac=${net_default_mac}\n"
               "fi\n"
               "if [ -n \"${bootbox_os}\" ]; then\n"
               "    echo \"BootBox: choice ${bootbox_os}\"\n"
               "    set timeout_style=hidden\n"
               "else\n"
               "    echo \"BootBox: no answer, default ${default}\"\n"
               "    set timeout=%d\n"
               "    if [ -n \"${theme}\" ]; then\n"
               "        set theme=${bootbox_thema}/keine-antwort-%s.txt\n"
               "    fi\n"
               "fi\n\n"
               "function bootbox_melden {\n"
               "    set bootbox_stumm=1\n"
               "    if [ -n \"${bootbox_os}\" ]; then\n"
               "        if ! source (http,${bootbox})/gebootet/$1?mac=${net_default_mac}; then\n"
               "            source (http,${bootbox})/gebootet/$1?mac=${net_default_mac}\n"
               "        fi\n"
               "    fi\n"
               "}\n",
               p->name, p->sys[p->default_os].name, BB_GRUB_MENU_S, box && box[0] ? box : "bootbox.local", def,
               BB_GRUB_MENU_S, lang, lang, BB_GRUB_MENU_S, lang);
    for (int i = 0; i < p->sys_n; i++) {
        const bb_system_t *s = &p->sys[i];
        char name[BB_NAME_LEN];
        grub_text(name, sizeof name, s->name);
        q = append(buf, n, q, "\nmenuentry \"%s\" --id %s", name, s->id);
        if (class_valid(s->logo) && !bb_logo_is_custom(s->logo)) q = append(buf, n, q, " --class %s", s->logo);
        char b = first_letter(name);
        if (b) q = append(buf, n, q, " --class buchstabe_%c", b);
        q = append(buf, n, q, " {\n    bootbox_melden %s\n", s->id);
        if (path_valid(s->efi)) {
            q = append(buf, n, q,
                       "    if search --no-floppy --file --set=root %s; then\n"
                       "        chainloader %s\n"
                       "    else\n"
                       "        unset bootbox_stumm\n"
                       "        echo \"%s: %s\"\n"
                       "    fi\n}\n",
                       s->efi, s->efi, TX("Startdatei nicht gefunden", "Boot file not found"), s->efi);
        } else {
            q = append(buf, n, q, "    unset bootbox_stumm\n    echo \"%s %s\"\n}\n",
                       TX("Keine Startdatei eingestellt für", "No boot file set for"), name);
        }
    }
    q = append(buf, n, q, "\nmenuentry \"UEFI\" --id firmware --class uefi {\n    fwsetup\n}\n");
    return q;
}

/* ------------------------------------------------------------------ Network side */

void bb_pc_seen(bb_t *bb, int pc, bool on)
{
    if (!bb_pc_valid(bb, pc)) return;
    bb_pc_t *p = &bb->pc[pc];
    bb_power_t now = on ? BB_POWER_ON : BB_POWER_OFF;
    if (now == p->power) return;
    bb_power_t before = p->power;
    p->power = now;
    p->power_since_ms = bb->now_ms;
    if (on) {
        bb_log(bb, TX("%s ist an", "%s is on"), p->name);
    } else if (before == BB_POWER_ON) {
        /* "running" stays: if the PC comes back without a new GRUB start (short dropout), the same system
           is running. Only the next fetch by GRUB resets it. */
        bb_log(bb, TX("%s ist aus", "%s is off"), p->name);
    }
    changed(bb);
}

/* ------------------------------------------------------------------ Display */

int bb_countdown_left_s(const bb_t *bb, int pc)
{
    if (!bb_pc_valid(bb, pc) || bb->pc[pc].phase != BB_PHASE_COUNTDOWN) return 0;
    int32_t left = (int32_t)(bb->pc[pc].countdown_end_ms - bb->now_ms);
    if (left <= 0) return 0;
    return (left + 999) / 1000;
}

void bb_status_line(const bb_t *bb, int pc, char *buf, size_t n)
{
    if (!bb_pc_valid(bb, pc)) {
        snprintf(buf, n, "-");
        return;
    }
    const bb_pc_t *p = &bb->pc[pc];
    switch (p->phase) {
    case BB_PHASE_COUNTDOWN: snprintf(buf, n, TX("Start in %d s", "Start in %d s"), bb_countdown_left_s(bb, pc)); return;
    case BB_PHASE_WAKING: snprintf(buf, n, TX("Wecke %s ...", "Waking %s ..."), p->name); return;
    case BB_PHASE_FETCHED: snprintf(buf, n, TX("Startet %s", "Starting %s"), bb_os_name(bb, pc, p->target)); return;
    case BB_PHASE_IDLE: break;
    }
    switch (p->power) {
    case BB_POWER_ON:
        if (p->running != BB_OS_NONE) snprintf(buf, n, TX("Läuft: %s", "Running: %s"), bb_os_name(bb, pc, p->running));
        else snprintf(buf, n, TX("%s läuft", "%s is on"), p->name);
        break;
    case BB_POWER_OFF: snprintf(buf, n, TX("%s ist aus", "%s is off"), p->name); break;
    default: snprintf(buf, n, TX("Suche %s", "Looking for %s"), p->name); break;
    }
}

static const char *phase_id(bb_phase_t p)
{
    switch (p) {
    case BB_PHASE_COUNTDOWN: return "countdown";
    case BB_PHASE_WAKING: return "waking";
    case BB_PHASE_FETCHED: return "fetched";
    default: return "idle";
    }
}

static const char *power_id(bb_power_t z)
{
    switch (z) {
    case BB_POWER_ON: return "on";
    case BB_POWER_OFF: return "off";
    default: return "unknown";
    }
}

static const char *result_id(bb_result_t r)
{
    switch (r) {
    case BB_RESULT_STARTED: return "started";
    case BB_RESULT_CANCELLED: return "cancelled";
    case BB_RESULT_NO_ANSWER: return "no_answer";
    default: return "none";
    }
}

size_t bb_json_text(char *dst, size_t n, const char *src)
{
    size_t k = 0;
    if (!n) return 0;
    for (; src && *src && k + 7 < n; src++) {
        unsigned char c = (unsigned char)*src;
        if (c == '"' || c == '\\') {
            dst[k++] = '\\';
            dst[k++] = (char)c;
        } else if (c < 0x20) {
            k += (size_t)snprintf(dst + k, n - k, "\\u%04x", c);
        } else {
            dst[k++] = (char)c;
        }
    }
    dst[k] = 0;
    return k;
}

static size_t os_json(const bb_t *bb, int pc, char *buf, size_t n, size_t q, bb_os_t os)
{
    if (bb_os_valid(bb, pc, os)) return append(buf, n, q, "\"%s\"", bb_os_id(bb, pc, os));
    return append(buf, n, q, "null");
}

size_t bb_status_json(const bb_t *bb, int pc, char *buf, size_t n)
{
    if (!bb_pc_valid(bb, pc)) return append(buf, n, 0, "null");
    const bb_pc_t *p = &bb->pc[pc];
    char status[64], status_j[96], name_j[64];
    bb_status_line(bb, pc, status, sizeof status);
    bb_json_text(status_j, sizeof status_j, status);
    bb_json_text(name_j, sizeof name_j, p->name);
    size_t q = 0;
    q = append(buf, n, q, "{\"pc\":%d,\"name\":\"%s\",\"status\":\"%s\",\"phase\":\"%s\",\"target\":", pc, name_j,
               status_j, phase_id(p->phase));
    q = os_json(bb, pc, buf, n, q, p->target);
    q = append(buf, n, q, ",\"countdown\":%d,\"power\":\"%s\",\"running\":", bb_countdown_left_s(bb, pc),
               power_id(p->power));
    q = os_json(bb, pc, buf, n, q, p->power == BB_POWER_ON ? p->running : BB_OS_NONE);
    q = append(buf, n, q, ",\"next\":");
    q = os_json(bb, pc, buf, n, q, bb_next_os(bb, pc));
    q = append(buf, n, q, ",\"default\":");
    q = os_json(bb, pc, buf, n, q, p->default_os);
    q = append(buf, n, q, ",\"result\":\"%s\",\"result_seq\":%lu,\"grub_ago_s\":", result_id(p->result),
               (unsigned long)p->result_seq);
    if (p->grub_seen) q = append(buf, n, q, "%lu", (unsigned long)((bb->now_ms - p->grub_ms) / 1000u));
    else q = append(buf, n, q, "null");
    q = append(buf, n, q, ",\"queue\":[");
    for (int i = 0; i < p->queue_n; i++) q = append(buf, n, q, "%s\"%s\"", i ? "," : "", bb_os_id(bb, pc, p->queue[i]));
    q = append(buf, n, q,
               "],\"settings\":{\"default\":\"%s\",\"brightness\":%u,\"screensaver_s\":%u,"
               "\"countdown_s\":%u,\"grub_timeout_s\":%u,\"language\":\"%s\",\"screensaver_brightness\":%u,\"screen_off_s\":%u},"
               "\"hidden\":%s}",
               bb_os_id(bb, pc, p->default_os), (unsigned)bb->settings.brightness, (unsigned)bb->settings.screensaver_s,
               (unsigned)bb->settings.countdown_s, (unsigned)bb->settings.grub_timeout_s,
               bb->settings.language == BB_LANG_EN ? "en" : "de", (unsigned)bb->settings.screensaver_brightness,
               (unsigned)bb->settings.screen_off_s,
               p->hidden ? "true" : "false");
    return q;
}

size_t bb_systems_json(const bb_t *bb, int pc, char *buf, size_t n)
{
    if (!bb_pc_valid(bb, pc)) return append(buf, n, 0, "[]");
    const bb_pc_t *p = &bb->pc[pc];
    size_t q = append(buf, n, 0, "[");
    for (int i = 0; i < p->sys_n; i++) {
        const bb_system_t *s = &p->sys[i];
        char name[BB_NAME_LEN * 2], logo[BB_LOGO_LEN * 2], efi[BB_EFI_LEN * 2];
        bb_json_text(name, sizeof name, s->name);
        bb_json_text(logo, sizeof logo, s->logo);
        bb_json_text(efi, sizeof efi, s->efi);
        q = append(buf, n, q, "%s{\"id\":\"%s\",\"name\":\"%s\",\"logo\":\"%s\",\"color\":\"#%06lx\",\"efi\":\"%s\"}",
                   i ? "," : "", s->id, name, logo, (unsigned long)s->color, efi);
    }
    return append(buf, n, q, "]");
}

size_t bb_pcs_json(const bb_t *bb, char *buf, size_t n)
{
    size_t q = append(buf, n, 0, "[");
    for (int i = 0; i < bb->pc_n; i++) {
        const bb_pc_t *p = &bb->pc[i];
        char name[BB_NAME_LEN * 2], mac[18] = "";
        bb_json_text(name, sizeof name, p->name);
        if (p->mac_set) bb_mac_text(p->mac, mac);
        q = append(buf, n, q,
                   "%s{\"pc\":%d,\"name\":\"%s\",\"mac\":\"%s\",\"ip\":\"%s\",\"power\":\"%s\",\"phase\":\"%s\",\"running\":",
                   i ? "," : "", i, name, mac, p->ip, power_id(p->power), phase_id(p->phase));
        q = os_json(bb, i, buf, n, q, p->power == BB_POWER_ON ? p->running : BB_OS_NONE);
        q = append(buf, n, q, ",\"next\":");
        q = os_json(bb, i, buf, n, q, bb_next_os(bb, i));
        q = append(buf, n, q, ",\"learning\":%s,\"hidden\":%s}", bb->learning == i ? "true" : "false",
                   p->hidden ? "true" : "false");
    }
    return append(buf, n, q, "]");
}
