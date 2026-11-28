/*
 * BootBox core: PCs, system tables, queues and the rules of the boot choice.
 *
 * Plain C without ESP-IDF, so the same code runs in the firmware, in the LVGL simulator and in the host tests.
 * Time always comes from outside (milliseconds).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Limits */
#define BB_PC_MAX 4
#define BB_SYSTEMS_MAX 6
#define BB_GRUB_MENU_S 5 /* GRUB menu time when the box does not answer */
#define BB_QUEUE_MAX 8
#define BB_LOG_MAX 40
#define BB_LOG_TEXT 80

#define BB_ID_LEN 16   /* GRUB menu id: a-z 0-9 _ -, at most 15 characters */
#define BB_NAME_LEN 24 /* UTF-8, at most 23 bytes */
#define BB_LOGO_LEN 16 /* "windows" (built in), "custom3" (uploaded), "" = letter tile */
#define BB_EFI_LEN 72  /* boot file for the generated grub.cfg, "" = none */

/* Uploaded logos are called "custom<N>" (N = slot in flash) */
#define BB_LOGO_CUSTOM "custom"

/* Index into the system table of a PC; -1 = none */
typedef int bb_os_t;
#define BB_OS_NONE (-1)

typedef struct {
    char id[BB_ID_LEN];
    char name[BB_NAME_LEN];
    char logo[BB_LOGO_LEN];
    uint32_t color; /* 0xRRGGBB, for the letter tile and as accent */
    char efi[BB_EFI_LEN];
} bb_system_t;

/* What the box is doing for a PC right now. */
typedef enum {
    BB_PHASE_IDLE = 0,  /* nothing running */
    BB_PHASE_COUNTDOWN, /* about to wake, can be cancelled */
    BB_PHASE_WAKING,    /* magic packet sent, waiting for GRUB */
    BB_PHASE_FETCHED,   /* GRUB has fetched boot.cfg */
} bb_phase_t;

/* What the box knows about the PC (ARP). */
typedef enum {
    BB_POWER_UNKNOWN = 0,
    BB_POWER_OFF,
    BB_POWER_ON,
} bb_power_t;

/* Outcome of the last run, for the display */
typedef enum {
    BB_RESULT_NONE = 0,
    BB_RESULT_STARTED,
    BB_RESULT_CANCELLED,
    BB_RESULT_NO_ANSWER,
} bb_result_t;

typedef enum {
    BB_LANG_DE = 0,
    BB_LANG_EN = 1,
} bb_lang_t;

/* Settings of the box (for all PCs) */
typedef struct {
    uint8_t brightness;             /* 5..100 percent */
    uint16_t screensaver_s;         /* screensaver after this many seconds, 0 = never */
    uint8_t countdown_s;            /* countdown before waking */
    uint8_t grub_timeout_s;         /* time for a key under the splash when the box has chosen */
    uint8_t language;               /* bb_lang_t */
    uint8_t screensaver_brightness; /* percent, 0 = display off */
    uint16_t screen_off_s;          /* display off this long after the screensaver appeared, 0 = never */
} bb_settings_t;

/* A PC with its own system table, queue and run */
typedef struct {
    /* settings (saved) */
    char name[BB_NAME_LEN];
    uint8_t mac[6];
    bool mac_set;
    char ip[16];
    bb_system_t sys[BB_SYSTEMS_MAX];
    int sys_n;
    bb_os_t default_os; /* what GRUB gets without a choice */
    bool hidden;        /* test PC: not on the display, GRUB, API and MCP keep working */

    /* queue: every start takes position 1, whatever triggered it (saved) */
    bb_os_t queue[BB_QUEUE_MAX];
    int queue_n;

    /* runtime */
    bb_phase_t phase;
    bb_os_t target; /* countdown/waking: which system */
    uint32_t phase_since_ms;
    uint32_t countdown_end_ms;
    bb_power_t power;
    uint32_t power_since_ms;
    bb_os_t running; /* reported by GRUB, valid while ON */
    bb_os_t fetched; /* what GRUB got last */
    uint32_t fetched_ms;
    int fetched_source;   /* internal: where the fetched system came from */
    bool fetched_pending; /* internal: fetched, report still missing */
    bb_result_t result;
    uint32_t result_seq;
    uint32_t grub_ms; /* last contact from GRUB (connection test of the setup) */
    bool grub_seen;
} bb_pc_t;

typedef struct {
    uint32_t time_ms; /* box time (since start) */
    int64_t unix_s;   /* 0 while there is no NTP time */
    char text[BB_LOG_TEXT];
} bb_log_entry_t;

typedef struct bb bb_t;

typedef struct {
    void *ctx;
    void (*wake)(void *ctx, int pc);           /* send the magic packet */
    void (*changed)(void *ctx);                /* redraw the UI */
    void (*log)(void *ctx, const char *t);     /* also write the line to the SD card */
    void (*save_settings)(void *ctx);          /* bb->settings */
    void (*save_pc)(void *ctx, int pc);        /* name, MAC, IP, systems, default, queue */
    void (*save_pcs)(void *ctx);               /* number and order of the PCs */
} bb_hooks_t;

struct bb {
    bb_settings_t settings;
    bb_hooks_t hooks;
    bb_pc_t pc[BB_PC_MAX];
    int pc_n;
    int learning; /* PC that takes the MAC of the next unknown GRUB, otherwise -1 */

    uint32_t now_ms;
    int64_t unix_s;

    bb_log_entry_t log[BB_LOG_MAX];
    int log_n; /* written in total */
};

/* Time limits of a run */
#define BB_WAKE_TIMEOUT_MS (60u * 1000u)    /* GRUB has to fetch within this time (180 s until 1.0.1) */
#define BB_FETCHED_TIMEOUT_MS (30u * 1000u) /* without a report the fetched system counts as started after this */

/* ---------------------------------------------------------------- Templates */

/* Built-in templates for systems (name, GRUB id, logo, color, boot file) */
int bb_template_count(void);
const bb_system_t *bb_template(int i);
const bb_system_t *bb_template_find(const char *id_or_logo);

/* ---------------------------------------------------------------- Setup */

void bb_default_settings(bb_settings_t *s);
/* New PC with Windows as its only system (or the three systems of the 0.x firmware when legacy = true) */
void bb_pc_defaults(bb_pc_t *pc, const char *name, bool legacy);
void bb_core_init(bb_t *bb, const bb_settings_t *s, const bb_hooks_t *h, uint32_t now_ms);
/* Reset the runtime fields of a loaded PC and check its stored values (after loading from storage) */
void bb_pc_runtime_init(bb_t *bb, int pc);
void bb_set_time(bb_t *bb, uint32_t now_ms, int64_t unix_s);
void bb_tick(bb_t *bb, uint32_t now_ms);

/* ---------------------------------------------------------------- Checks */

bool bb_id_valid(const char *id);
bool bb_os_valid(const bb_t *bb, int pc, bb_os_t os);
bool bb_pc_valid(const bb_t *bb, int pc);
const char *bb_os_name(const bb_t *bb, int pc, bb_os_t os); /* "Windows" */
const char *bb_os_id(const bb_t *bb, int pc, bb_os_t os);   /* "windows" (GRUB menu id, API) */
bb_os_t bb_os_from_id(const bb_t *bb, int pc, const char *id);
const char *bb_pc_name(const bb_t *bb, int pc);

/* ---------------------------------------------------------------- Logos */

/* true for an uploaded logo id ("custom<N>", also the 0.x form "eigen<N>") */
bool bb_logo_is_custom(const char *logo);
/* Slot N of "custom<N>" (also "eigen<N>"), -1 if logo is not a custom logo id */
int bb_logo_custom_slot(const char *logo);
/* Rewrites the 0.x form "eigen<N>" to "custom<N>" in place; other ids stay */
void bb_logo_normalize(char *logo, size_t n);

/* ---------------------------------------------------------------- Changing PCs and systems */

typedef enum {
    BB_OK = 0,
    BB_ERR_INVALID, /* unusable values */
    BB_ERR_ID,      /* id empty, invalid or used twice */
    BB_ERR_FULL,    /* limit reached */
    BB_ERR_BUSY     /* the PC is being woken or is starting */
} bb_err_t;
const char *bb_err_text(const bb_t *bb, bb_err_t e);

/* Replaces the system table. Queue, target and running system follow their id; what no longer exists drops out
   of the queue. default_os is an index into the new table. */
bb_err_t bb_set_systems(bb_t *bb, int pc, const bb_system_t *sys, int n, bb_os_t default_os);
bb_err_t bb_pc_set_data(bb_t *bb, int pc, const char *name, const uint8_t *mac, const char *ip);
int bb_pc_add(bb_t *bb, const char *name); /* returns the index or -1 */
bb_err_t bb_pc_remove(bb_t *bb, int pc);
void bb_learn(bb_t *bb, int pc); /* -1 stops */
/* Hide a PC (test PC): it is missing on the display. The last visible PC cannot be hidden. */
bb_err_t bb_pc_hide(bb_t *bb, int pc, bool hide);
/* Visible on the display? If all are hidden (for example after a removal), all count as visible. */
bool bb_pc_visible(const bb_t *bb, int pc);
int bb_pcs_visible(const bb_t *bb);  /* number of visible PCs */
int bb_first_visible(const bb_t *bb); /* first visible PC (for the screensaver) */

/* ---------------------------------------------------------------- Operation (display, web, API, MCP) */

typedef enum {
    BB_CHOICE_COUNTDOWN = 0, /* PC is off: countdown running */
    BB_CHOICE_QUEUED,        /* PC is running: now at position 1 of the queue */
    BB_CHOICE_BUSY,          /* box is already waking */
    BB_CHOICE_INVALID,
    BB_CHOICE_FULL, /* PC is running, queue full */
} bb_choice_t;
bb_choice_t bb_choose(bb_t *bb, int pc, bb_os_t os, bool immediate);
const char *bb_choice_id(bb_choice_t c); /* "countdown", "queued", ... */
void bb_cancel(bb_t *bb, int pc);

bool bb_queue_append(bb_t *bb, int pc, bb_os_t os);
bool bb_queue_insert(bb_t *bb, int pc, int idx, bb_os_t os); /* idx 0 = position 1 */
void bb_queue_remove(bb_t *bb, int pc, int idx);
void bb_queue_move(bb_t *bb, int pc, int from, int to);
void bb_queue_clear(bb_t *bb, int pc);
void bb_queue_set(bb_t *bb, int pc, const bb_os_t *list, int n);

void bb_set_settings(bb_t *bb, const bb_settings_t *s);

/* ---------------------------------------------------------------- GRUB side */

/* Which PC is asking? mac may be NULL (unknown), ip may be "". Returns -1 for a foreign device. */
int bb_pc_find(bb_t *bb, const uint8_t *mac, const char *ip);
bb_os_t bb_next_os(const bb_t *bb, int pc); /* target, else position 1, else default */
/* pc = -1: foreign device, gets only the default of the first PC and changes nothing */
size_t bb_boot_cfg(bb_t *bb, int pc, char *buf, size_t n);
void bb_booted(bb_t *bb, int pc, bb_os_t os);
/* Complete grub.cfg for this PC (setup, guide). box = address of the box. */
size_t bb_grub_cfg(const bb_t *bb, int pc, const char *box, char *buf, size_t n);

/* ---------------------------------------------------------------- Network side (ARP probe) */

void bb_pc_seen(bb_t *bb, int pc, bool on);

/* ---------------------------------------------------------------- Display */

void bb_status_line(const bb_t *bb, int pc, char *buf, size_t n);
int bb_countdown_left_s(const bb_t *bb, int pc);
const bb_log_entry_t *bb_log_get(const bb_t *bb, int i); /* 0 = newest */
int bb_log_count(const bb_t *bb);
void bb_log(bb_t *bb, const char *fmt, ...);
/* Text in the configured language */
const char *bb_tx(const bb_t *bb, const char *de, const char *en);

/* ---------------------------------------------------------------- JSON for web and API */

/* State of one PC ("state" in /api/status) */
size_t bb_status_json(const bb_t *bb, int pc, char *buf, size_t n);
/* System table of a PC as a JSON list */
size_t bb_systems_json(const bb_t *bb, int pc, char *buf, size_t n);
/* Short overview of all PCs */
size_t bb_pcs_json(const bb_t *bb, char *buf, size_t n);
/* String as JSON text (without quotes) */
size_t bb_json_text(char *dst, size_t n, const char *src);
void bb_mac_text(const uint8_t mac[6], char out[18]);
bool bb_mac_parse(const char *t, uint8_t mac[6]);

/* ---------------------------------------------------------------- Legacy names from 0.x (read only) */

/* The 0.x (German) name of an English request key of the HTTP API and MCP, e.g. "immediate" -> "sofort",
   or NULL if the key had the same name before. Requests read the new key first, then this one. Responses use
   only the new keys. */
const char *bb_legacy_key(const char *key);

#ifdef __cplusplus
}
#endif
