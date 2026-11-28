/*
 * BootBox UI, version 3 (1.0): freely configurable systems, several PCs, two languages.
 * Design after the Trap5 CI "Onyx": black and onyx, ivory for text, gold only as a line or text, Work Sans.
 * The OS logos (assets/os-logos/ORIGIN.md) carry the color, there are hardly any frames.
 *
 * Pages: PCs (only with more than one PC), home (1 to 6 tiles), run (logo, ring, one line), queue, settings
 * (one page), Wi-Fi setup, keyboard. Log, countdown, systems, screensaver timeout and technical details are in
 * the web UI.
 *
 * Idle: after the screensaver timeout a dimmed screensaver with the BootBox logo; a tap opens the home page of
 * the first PC. Hidden test PCs never appear on the display.
 *
 * Queue: every start of the PC takes position 1. Positions are added with "+ Position n", hold and drag to
 * reorder, swipe left or right to delete.
 *
 * Start-up: bb_ui_start builds all pages, then the splash (bb_splash.c) plays over the home page.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include "bb_ui.h"

#include "bb_splash.h"

#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(bb_font_12)
LV_FONT_DECLARE(bb_font_14)
LV_FONT_DECLARE(bb_font_16b)
LV_FONT_DECLARE(bb_font_18b)
LV_FONT_DECLARE(bb_font_22b)
LV_FONT_DECLARE(bb_font_44b)

/* Onyx */
#define COLOR_BLACK lv_color_hex(0x060606)
#define COLOR_ONYX lv_color_hex(0x121212)
#define COLOR_SHEEN lv_color_hex(0x1C1B19)
#define COLOR_EDGE lv_color_hex(0x2A2925)
#define COLOR_TEXT lv_color_hex(0xF2EEE6)
#define COLOR_QUIET lv_color_hex(0xA9A59C)
#define COLOR_MUTED lv_color_hex(0x6E6A62)
#define COLOR_GOLD lv_color_hex(0xD9C07E)
#define RING_WIDTH 5 /* countdown and waking ring */
#define COLOR_GOLD_LIGHT lv_color_hex(0xEBD9A4)
#define COLOR_GOLD_DEEP lv_color_hex(0xB08A38)
/* states (own addition, the CI has none) */
#define COLOR_ON lv_color_hex(0x7FC48A)
#define COLOR_ERROR lv_color_hex(0xE07A6A)

#define MARGIN 8
#define HEADER_H 26
#define TILES_Y0 34
#define FOOTER_Y 286
#define TILES_H (FOOTER_Y - TILES_Y0 - 4) /* room for the tiles */

static bb_t *CORE;
static bb_ui_platform_t PLAT;
static int CUR = 0; /* PC shown by home, run and queue */
#define PC (&CORE->pc[CUR])
#define T(de, en) bb_tx(CORE, de, en)

static lv_obj_t *s_home, *s_run, *s_queue, *s_settings, *s_setup, *s_keyboard, *s_pcs;
static bb_ui_page_t s_active = BB_UI_PAGE_HOME;
static uint32_t s_logo_rev = 1; /* counts every upload */

/* Home */
static lv_obj_t *hm_dot, *hm_status, *hm_pick, *hm_gear, *hm_tiles;
static lv_obj_t *hm_tile[BB_SYSTEMS_MAX], *hm_name[BB_SYSTEMS_MAX], *hm_sub[BB_SYSTEMS_MAX],
    *hm_subdot[BB_SYSTEMS_MAX];
static int hm_n = 0;
static bool hm_grid = false;
static int hm_h = 76; /* height of the tiles (before the first layout LVGL returns 0) */
static uint32_t hm_rev = 0;
static lv_obj_t *hm_footer, *hm_footer_text, *hm_footer_more, *hm_footer_line, *hm_ghost, *hm_ghost_logo, *hm_ghost_name;
static bool hm_dragging = false;
static bb_os_t hm_drag_os = BB_OS_NONE;
static lv_timer_t *hm_flash_timer;

/* Run */
static lv_obj_t *rn_logo, *rn_name, *rn_arc, *rn_spinner, *rn_line, *rn_button, *rn_button_text;
static uint32_t rn_result_seq[BB_PC_MAX];
static bb_phase_t rn_phase[BB_PC_MAX];
static lv_timer_t *rn_home_timer = NULL;
static char rn_logo_key[48];

/* Queue */
#define Q_CARD_H 64 /* cards like the tiles of the home page */
#define Q_GAP 6
#define Q_STEP (Q_CARD_H + Q_GAP)
#define Q_LIST_Y (HEADER_H + 6)
#define Q_LIST_H (BB_UI_HEIGHT - Q_LIST_Y)
#define Q_SWIPE_OFF 48
#define Q_LOGO_X 8  /* Logo 44 px */
#define Q_TEXT_X 60 /* text right next to the logo, room on the right */
static lv_obj_t *q_list, *q_help, *q_menu, *q_menu_title, *q_menu_list, *q_title;
static int q_drag_from = -1, q_drag_to = -1;
static int q_swipe = -1;   /* row being swiped right now */
static lv_point_t q_press; /* start of the press */
static uint32_t q_rev = 0;

/* Settings */
static lv_obj_t *se_content, *se_title_default, *se_default_box, *se_brightness, *se_qr, *se_web, *se_lang[2], *se_wifi_text,
    *se_title_brightness, *se_title_lang, *se_title_web, *se_header_title;

/* Setup, keyboard */
static lv_obj_t *su_qr, *su_text, *su_button_text, *su_title, *kb_networks, *kb_field, *kb_keyboard, *kb_title;
static char kb_ssid[33];
static bb_ui_network_t kb_network_list[12];

/* PCs */
static lv_obj_t *pc_list, *pc_title;
static uint32_t pc_rev = 0;

/* Screensaver, notice */
LV_IMAGE_DECLARE(bb_brand_96);
static lv_obj_t *saver, *saver_group, *saver_status, *notice;
static lv_timer_t *notice_timer;
static bool saver_active = false;
static bool saver_dark = false; /* screensaver shown long enough: backlight off */
static uint32_t saver_since_ms;
static int saver_step = 0;

/* more than one PC on the display (hidden ones do not count) */
static bool several(void) { return bb_pcs_visible(CORE) > 1; }

static void show(lv_obj_t *o, bool yes)
{
    if (yes) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static uint32_t mix(uint32_t h, const char *s)
{
    for (; s && *s; s++) h = h * 31u + (uint8_t)*s;
    return h;
}

/* ------------------------------------------------------------------ Building blocks */

static lv_obj_t *page_new(void)
{
    lv_obj_t *o = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(o, COLOR_BLACK, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(o, COLOR_TEXT, 0);
    lv_obj_set_style_text_font(o, &bb_font_14, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *label_new(lv_obj_t *parent, const lv_font_t *f, lv_color_t c, const char *t)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, t);
    return l;
}

/* panel without a frame; clickable with sheen and gold edge when pressed */
static lv_obj_t *panel(lv_obj_t *parent, bool clickable)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_style_bg_color(o, COLOR_ONYX, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, 10, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    if (clickable) {
        lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(o, COLOR_SHEEN, LV_STATE_PRESSED);
        lv_obj_set_style_border_width(o, 1, LV_STATE_PRESSED);
        lv_obj_set_style_border_color(o, COLOR_GOLD, LV_STATE_PRESSED);
    } else {
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    }
    return o;
}

/* invisible tap area (for symbols and text buttons) */
static lv_obj_t *tap_area(lv_obj_t *parent, int w, int h, lv_event_cb_t cb, void *ud)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(o, COLOR_SHEEN, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, 8, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    if (cb) lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, ud);
    return o;
}

static lv_obj_t *gold_line(lv_obj_t *parent, int x, int y, int w)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_size(o, w, 1);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, COLOR_GOLD_DEEP, 0);
    lv_obj_set_style_bg_grad_color(o, COLOR_GOLD_LIGHT, 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_HOR, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static lv_obj_t *dot(lv_obj_t *parent, int d, lv_color_t c)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_size(o, d, d);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

/* logo of a system: built in, uploaded or a letter tile in the color of the system */
static const lv_image_dsc_t *logo_image(const bb_system_t *s, int g)
{
    if (!s || !s->logo[0]) return NULL;
    if (bb_logo_is_custom(s->logo)) return PLAT.logo_custom ? PLAT.logo_custom(s->logo, g) : NULL;
    return bb_logo_builtin(s->logo, g);
}

static lv_obj_t *logo_new(lv_obj_t *parent, const bb_system_t *s, int g)
{
    const lv_image_dsc_t *d = logo_image(s, g);
    if (d) {
        lv_obj_t *i = lv_image_create(parent);
        lv_image_set_src(i, d);
        return i;
    }
    /* letter tile: first letter of the name on the system color */
    lv_obj_t *k = lv_obj_create(parent);
    lv_obj_set_size(k, g, g);
    lv_obj_set_style_radius(k, g / 5, 0);
    lv_obj_set_style_border_width(k, 0, 0);
    lv_obj_set_style_pad_all(k, 0, 0);
    lv_obj_remove_flag(k, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(k, LV_OBJ_FLAG_CLICKABLE);
    uint32_t f = s ? s->color : 0x6E6A62;
    lv_obj_set_style_bg_color(k, lv_color_hex(f), 0);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
    char b[5] = "?";
    if (s && s->name[0]) {
        size_t l = 1;
        unsigned char c = (unsigned char)s->name[0];
        if (c >= 0xC0) l = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        memcpy(b, s->name, l);
        b[l] = 0;
        if (l == 1 && b[0] >= 'a' && b[0] <= 'z') b[0] = (char)(b[0] - 32);
    }
    unsigned light = ((f >> 16) & 0xFF) * 3 + ((f >> 8) & 0xFF) * 6 + (f & 0xFF);
    lv_obj_t *l = label_new(k, g >= 40 ? &bb_font_22b : &bb_font_12, light > 1300 ? COLOR_BLACK : COLOR_TEXT, b);
    lv_obj_center(l);
    return k;
}

static void back_cb(lv_event_t *e);

/* header of a sub page: arrow, title, gold line. Returns the title */
static lv_obj_t *header(lv_obj_t *page)
{
    /* the whole header is the back area: small areas are hard to hit at the edge of the rounded panel */
    lv_obj_t *z = tap_area(page, BB_UI_WIDTH, HEADER_H + 4, back_cb, NULL);
    lv_obj_set_pos(z, 0, 0);
    lv_obj_set_style_radius(z, 0, 0);
    lv_obj_t *pf = label_new(z, &bb_font_16b, COLOR_TEXT, LV_SYMBOL_LEFT);
    lv_obj_align(pf, LV_ALIGN_LEFT_MID, 14, -2);
    lv_obj_t *t = label_new(page, &bb_font_16b, COLOR_TEXT, "");
    lv_obj_set_pos(t, 36, 4);
    lv_obj_set_size(t, BB_UI_WIDTH - 44, 20);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    gold_line(page, 12, HEADER_H, BB_UI_WIDTH - 24);
    return t;
}

/* text button: gold text without a frame */
static lv_obj_t *text_button(lv_obj_t *parent, const char *t, lv_event_cb_t cb)
{
    lv_obj_t *b = tap_area(parent, BB_UI_WIDTH - 2 * MARGIN, 36, cb, NULL);
    lv_obj_t *l = label_new(b, &bb_font_16b, COLOR_GOLD, t);
    lv_obj_center(l);
    return b;
}

/* outline button for rare actions */
static lv_obj_t *outline_button(lv_obj_t *parent, const char *t, lv_event_cb_t cb)
{
    lv_obj_t *b = tap_area(parent, BB_UI_WIDTH - 2 * MARGIN, 36, cb, NULL);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, COLOR_EDGE, 0);
    lv_obj_t *l = label_new(b, &bb_font_14, COLOR_TEXT, t);
    lv_obj_center(l);
    return b;
}

/* ------------------------------------------------------------------ Notice, screensaver */

static void notice_hide(lv_timer_t *t)
{
    (void)t;
    lv_obj_add_flag(notice, LV_OBJ_FLAG_HIDDEN);
    notice_timer = NULL;
}

void bb_ui_notice(const char *t)
{
    lv_label_set_text(lv_obj_get_child(notice, 0), t);
    lv_obj_remove_flag(notice, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(notice);
    if (notice_timer) lv_timer_delete(notice_timer);
    notice_timer = lv_timer_create(notice_hide, 2000, NULL);
    lv_timer_set_repeat_count(notice_timer, 1);
}

void bb_ui_brightness_changed(void)
{
    if (!PLAT.brightness) return;
    if (!saver_active) PLAT.brightness(CORE->settings.brightness);
    else PLAT.brightness(saver_dark ? 0 : CORE->settings.screensaver_brightness);
}

lv_obj_t *bb_ui_screensaver(void) { return saver_active ? saver : NULL; }
bool bb_ui_screen_dark(void) { return saver_active && saver_dark; }

static void display_wake(void)
{
    if (!saver_active) return;
    saver_active = false;
    saver_dark = false;
    lv_obj_add_flag(saver, LV_OBJ_FLAG_HIDDEN);
    bb_ui_brightness_changed();
}

/* tap on the screensaver: home page of the first PC */
static void saver_cb(lv_event_t *e)
{
    (void)e;
    bb_ui_pc(bb_first_visible(CORE));
    bb_ui_page(BB_UI_PAGE_HOME);
    display_wake();
    lv_display_trigger_activity(NULL);
}

static void saver_text(void)
{
    char t[64];
    int i = bb_first_visible(CORE);
    const bb_pc_t *p = &CORE->pc[i];
    if (p->power == BB_POWER_ON && p->running >= 0 && p->running < p->sys_n)
        snprintf(t, sizeof t, T("%s: %s", "%s: %s"), p->name, p->sys[p->running].name);
    else if (p->power == BB_POWER_ON) snprintf(t, sizeof t, T("%s an", "%s on"), p->name);
    else if (p->power == BB_POWER_OFF) snprintf(t, sizeof t, T("%s aus", "%s off"), p->name);
    else snprintf(t, sizeof t, "%s", p->name);
    if (strcmp(lv_label_get_text(saver_status), t) != 0) lv_label_set_text(saver_status, t);
}

/* the logo moves slowly between a few fixed places, so nothing burns in */
static void saver_wander(lv_timer_t *t)
{
    (void)t;
    static const int8_t OFFSETS[][2] = {{0, 0}, {-4, 18}, {3, 34}, {-2, -14}, {4, 6}, {-3, 40}, {2, -22}};
    if (!saver_active) return;
    saver_step = (saver_step + 1) % (int)(sizeof OFFSETS / sizeof OFFSETS[0]);
    lv_obj_align(saver_group, LV_ALIGN_CENTER, OFFSETS[saver_step][0], OFFSETS[saver_step][1] - 20);
}

static void saver_show(void)
{
    saver_active = true;
    saver_dark = false;
    saver_since_ms = lv_tick_get();
    saver_step = 0;
    lv_obj_align(saver_group, LV_ALIGN_CENTER, 0, -20);
    saver_text();
    lv_obj_remove_flag(saver, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(saver);
    bb_ui_brightness_changed();
    /* the home page of the first PC is already underneath */
    bb_ui_pc(bb_first_visible(CORE));
    bb_ui_page(BB_UI_PAGE_HOME);
}

static bool all_idle(void)
{
    for (int i = 0; i < CORE->pc_n; i++)
        if (bb_pc_visible(CORE, i) && CORE->pc[i].phase != BB_PHASE_IDLE) return false;
    return true;
}

static void awake_timer_cb(lv_timer_t *t)
{
    (void)t;
    uint16_t saver_s = CORE->settings.screensaver_s;
    uint16_t off_s = CORE->settings.screen_off_s;
    /* the screensaver stays a while, then the display goes dark; a tap wakes it as before */
    if (saver_active && !saver_dark && off_s > 0 && lv_tick_elaps(saver_since_ms) >= (uint32_t)off_s * 1000u) {
        saver_dark = true;
        bb_ui_brightness_changed();
    }
    /* during the setup and the splash the display stays on: a page change would switch off the access point */
    if (saver_s == 0 || saver_active || !all_idle() || s_active == BB_UI_PAGE_SETUP || s_active == BB_UI_PAGE_KEYBOARD ||
        bb_splash_running())
        return;
    if (lv_display_get_inactive_time(NULL) > (uint32_t)saver_s * 1000u) saver_show();
}

/* ------------------------------------------------------------------ Navigation */

static lv_obj_t *page_obj(bb_ui_page_t s)
{
    switch (s) {
    case BB_UI_PAGE_RUN: return s_run;
    case BB_UI_PAGE_QUEUE: return s_queue;
    case BB_UI_PAGE_SETTINGS: return s_settings;
    case BB_UI_PAGE_SETUP: return s_setup;
    case BB_UI_PAGE_KEYBOARD: return s_keyboard;
    case BB_UI_PAGE_PCS: return s_pcs;
    default: return s_home;
    }
}

static void queue_fill(void);
static void settings_fill(void);
static void pcs_fill(void);
static void texts_set(void);

void bb_ui_pc(int pc)
{
    if (pc < 0 || pc >= CORE->pc_n || !bb_pc_visible(CORE, pc)) pc = bb_first_visible(CORE);
    if (pc != CUR) {
        CUR = pc;
        hm_rev = 0; /* rebuild the tiles */
    }
}

int bb_ui_active_pc(void) { return CUR; }

void bb_ui_page(bb_ui_page_t s)
{
    if (s == BB_UI_PAGE_PCS && !several()) s = BB_UI_PAGE_HOME;
    if (s == BB_UI_PAGE_QUEUE) {
        lv_obj_add_flag(q_menu, LV_OBJ_FLAG_HIDDEN);
        queue_fill();
    }
    if (s == BB_UI_PAGE_SETTINGS) settings_fill();
    if (s == BB_UI_PAGE_PCS) pcs_fill();
    if (s_active == BB_UI_PAGE_SETUP && s != BB_UI_PAGE_KEYBOARD && s != BB_UI_PAGE_SETUP &&
        PLAT.setup_stop) {
        PLAT.setup_stop();
    }
    s_active = s;
    lv_screen_load(page_obj(s));
    bb_ui_update();
}

static void go_home(void) { bb_ui_page(BB_UI_PAGE_HOME); }

static void back_cb(lv_event_t *e)
{
    (void)e;
    switch (s_active) {
    case BB_UI_PAGE_QUEUE:
        if (!lv_obj_has_flag(q_menu, LV_OBJ_FLAG_HIDDEN)) {
            lv_obj_add_flag(q_menu, LV_OBJ_FLAG_HIDDEN);
            return;
        }
        go_home();
        break;
    case BB_UI_PAGE_SETUP: bb_ui_page(BB_UI_PAGE_SETTINGS); break;
    case BB_UI_PAGE_KEYBOARD: bb_ui_page(BB_UI_PAGE_SETUP); break;
    case BB_UI_PAGE_SETTINGS: bb_ui_page(several() ? BB_UI_PAGE_PCS : BB_UI_PAGE_HOME); break;
    default: go_home(); break;
    }
}

/* ------------------------------------------------------------------ Home page */

static void footer_flash_end(lv_timer_t *t)
{
    (void)t;
    hm_flash_timer = NULL;
    lv_obj_set_style_text_color(hm_footer_text, COLOR_QUIET, 0);
}

static void footer_flash(void)
{
    lv_obj_set_style_text_color(hm_footer_text, COLOR_GOLD_LIGHT, 0);
    if (hm_flash_timer) lv_timer_delete(hm_flash_timer);
    hm_flash_timer = lv_timer_create(footer_flash_end, 1500, NULL);
    lv_timer_set_repeat_count(hm_flash_timer, 1);
}

static void tile_click(lv_event_t *e)
{
    bb_os_t os = (bb_os_t)(intptr_t)lv_event_get_user_data(e);
    if (hm_dragging) return;
    switch (bb_choose(CORE, CUR, os, false)) {
    case BB_CHOICE_COUNTDOWN:
    case BB_CHOICE_BUSY: bb_ui_page(BB_UI_PAGE_RUN); break;
    case BB_CHOICE_QUEUED: footer_flash(); break; /* PC is running: position 1, the tile shows it */
    case BB_CHOICE_FULL: bb_ui_notice(T("Warteschlange ist voll", "Queue is full")); break;
    default: break;
    }
}

static void footer_as_target(bool target)
{
    if (target) {
        lv_obj_remove_flag(hm_footer, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(hm_footer, MARGIN, FOOTER_Y - 10);
        lv_obj_set_size(hm_footer, BB_UI_WIDTH - 2 * MARGIN, 40);
        lv_obj_set_style_border_width(hm_footer, 1, 0);
        lv_obj_set_style_border_color(hm_footer, COLOR_GOLD, 0);
        lv_label_set_text(hm_footer_text, T("In die Warteschlange", "Add to queue"));
        lv_obj_set_style_text_color(hm_footer_text, COLOR_GOLD_LIGHT, 0);
        lv_obj_align(hm_footer_text, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_text_align(hm_footer_text, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_flag(hm_footer_more, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(hm_footer_line, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_set_pos(hm_footer, 0, FOOTER_Y);
        lv_obj_set_size(hm_footer, BB_UI_WIDTH, BB_UI_HEIGHT - FOOTER_Y);
        lv_obj_set_style_border_width(hm_footer, 0, 0);
        lv_obj_set_style_bg_opa(hm_footer, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(hm_footer_text, COLOR_QUIET, 0);
        lv_obj_align(hm_footer_text, LV_ALIGN_LEFT_MID, 12, 0);
        lv_obj_set_style_text_align(hm_footer_text, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_remove_flag(hm_footer_more, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(hm_footer_line, LV_OBJ_FLAG_HIDDEN);
    }
}

static void tile_drag(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    bb_os_t os = (bb_os_t)(intptr_t)lv_event_get_user_data(e);
    lv_indev_t *in = lv_indev_active();
    lv_point_t p = {0, 0};
    if (in) lv_indev_get_point(in, &p);
    bool over_target = p.y >= FOOTER_Y - 30;

    if (c == LV_EVENT_LONG_PRESSED) {
        if (!bb_os_valid(CORE, CUR, os)) return;
        hm_dragging = true;
        hm_drag_os = os;
        lv_obj_clean(hm_ghost_logo);
        lv_obj_center(logo_new(hm_ghost_logo, &PC->sys[os], 20));
        lv_label_set_text(hm_ghost_name, PC->sys[os].name);
        lv_obj_remove_flag(hm_ghost, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(hm_ghost, 26, p.y - 64);
        lv_obj_move_foreground(hm_ghost);
        footer_as_target(true);
    } else if (c == LV_EVENT_PRESSING && hm_dragging) {
        lv_obj_set_pos(hm_ghost, 26, p.y - 64);
        lv_obj_set_style_bg_opa(hm_footer, over_target ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(hm_footer, COLOR_SHEEN, 0);
    } else if ((c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) && hm_dragging) {
        lv_obj_add_flag(hm_ghost, LV_OBJ_FLAG_HIDDEN);
        bool done = c == LV_EVENT_RELEASED && over_target && bb_queue_append(CORE, CUR, hm_drag_os);
        hm_drag_os = BB_OS_NONE;
        hm_dragging = false;
        footer_as_target(false);
        bb_ui_update();
        if (done) footer_flash();
    }
}

static void footer_click(lv_event_t *e)
{
    (void)e;
    if (!hm_dragging) bb_ui_page(BB_UI_PAGE_QUEUE);
}

static void gear_click(lv_event_t *e)
{
    (void)e;
    bb_ui_page(BB_UI_PAGE_SETTINGS);
}

static void pc_pick_click(lv_event_t *e)
{
    (void)e;
    if (several()) bb_ui_page(BB_UI_PAGE_PCS);
}

/* revision of the tiles: table, PC and logos */
static uint32_t tiles_rev(void)
{
    uint32_t h = (uint32_t)CUR * 7919u + (uint32_t)PC->sys_n + s_logo_rev * 131u + (uint32_t)CORE->settings.language;
    for (int i = 0; i < PC->sys_n; i++) {
        h = mix(h, PC->sys[i].name);
        h = mix(h, PC->sys[i].logo);
        h = h * 31u + PC->sys[i].color;
    }
    return h ? h : 1;
}

/*
 * Layout by number: up to 3 systems wide tiles (76 px), 4 systems flatter (60 px),
 * 5 and 6 systems as a grid with two columns (logo on top, name below).
 */
static void tiles_build(void)
{
    lv_obj_clean(hm_tiles);
    hm_n = PC->sys_n;
    hm_grid = hm_n >= 5;
    int wide = BB_UI_WIDTH - 2 * MARGIN;
    int h = hm_n <= 3 ? 76 : hm_n == 4 ? 58 : 78;
    hm_h = h;
    int step = hm_n <= 3 ? 84 : hm_n == 4 ? 64 : 84;
    for (int i = 0; i < hm_n; i++) {
        lv_obj_t *k = panel(hm_tiles, true);
        hm_tile[i] = k;
        const bb_system_t *s = &PC->sys[i];
        if (hm_grid) {
            int w = (wide - 6) / 2;
            lv_obj_set_size(k, w, h);
            lv_obj_set_pos(k, (i % 2) * (w + 6), (i / 2) * step);
            lv_obj_t *l = logo_new(k, s, 44);
            lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 8);
            hm_name[i] = label_new(k, &bb_font_14, COLOR_TEXT, s->name);
            lv_obj_set_size(hm_name[i], w - 8, 18);
            lv_label_set_long_mode(hm_name[i], LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_align(hm_name[i], LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_align(hm_name[i], LV_ALIGN_BOTTOM_MID, 0, -6);
            hm_subdot[i] = dot(k, 8, COLOR_ON);
            lv_obj_align(hm_subdot[i], LV_ALIGN_TOP_RIGHT, -7, 7);
            hm_sub[i] = NULL;
        } else {
            lv_obj_set_size(k, wide, h);
            lv_obj_set_pos(k, 0, i * step);
            lv_obj_t *l = logo_new(k, s, 44);
            lv_obj_align(l, LV_ALIGN_LEFT_MID, 12, 0);
            hm_name[i] = label_new(k, &bb_font_18b, COLOR_TEXT, s->name);
            lv_obj_set_size(hm_name[i], wide - 70, 23);
            lv_label_set_long_mode(hm_name[i], LV_LABEL_LONG_DOT);
            lv_obj_set_pos(hm_name[i], 68, (h - 22) / 2);
            int uy = h >= 70 ? h - 33 : h - 22;
            hm_subdot[i] = dot(k, 6, COLOR_ON);
            lv_obj_set_pos(hm_subdot[i], 68, uy + 6);
            hm_sub[i] = label_new(k, &bb_font_12, COLOR_ON, "");
            lv_obj_set_pos(hm_sub[i], 68, uy);
        }
        void *ud = (void *)(intptr_t)i;
        lv_obj_add_event_cb(k, tile_click, LV_EVENT_SHORT_CLICKED, ud);
        lv_obj_add_event_cb(k, tile_drag, LV_EVENT_LONG_PRESSED, ud);
        lv_obj_add_event_cb(k, tile_drag, LV_EVENT_PRESSING, ud);
        lv_obj_add_event_cb(k, tile_drag, LV_EVENT_RELEASED, ud);
        lv_obj_add_event_cb(k, tile_drag, LV_EVENT_PRESS_LOST, ud);
    }
    hm_rev = tiles_rev();
}

static void home_build(void)
{
    s_home = page_new();
    /* header: state of the PC; with several PCs it leads to the PC list */
    hm_pick = tap_area(s_home, BB_UI_WIDTH - 44, HEADER_H, pc_pick_click, NULL);
    lv_obj_set_pos(hm_pick, 4, 0);
    hm_dot = dot(s_home, 6, COLOR_MUTED);
    lv_obj_set_pos(hm_dot, 12, 10);
    hm_status = label_new(s_home, &bb_font_14, COLOR_QUIET, "");
    lv_obj_set_pos(hm_status, 24, 4);
    lv_obj_set_size(hm_status, 108, 18);
    lv_label_set_long_mode(hm_status, LV_LABEL_LONG_DOT);
    lv_obj_remove_flag(hm_status, LV_OBJ_FLAG_CLICKABLE);
    hm_gear = tap_area(s_home, 40, HEADER_H, gear_click, NULL);
    lv_obj_set_pos(hm_gear, BB_UI_WIDTH - 40, 0);
    lv_obj_t *gear_sym = label_new(hm_gear, &bb_font_14, COLOR_QUIET, LV_SYMBOL_SETTINGS);
    lv_obj_center(gear_sym);
    gold_line(s_home, 12, HEADER_H, BB_UI_WIDTH - 24);

    hm_tiles = lv_obj_create(s_home);
    lv_obj_set_size(hm_tiles, BB_UI_WIDTH - 2 * MARGIN, TILES_H);
    lv_obj_set_pos(hm_tiles, MARGIN, TILES_Y0);
    lv_obj_set_style_bg_opa(hm_tiles, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hm_tiles, 0, 0);
    lv_obj_set_style_pad_all(hm_tiles, 0, 0);
    lv_obj_set_style_radius(hm_tiles, 0, 0);
    lv_obj_remove_flag(hm_tiles, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(hm_tiles, LV_OBJ_FLAG_CLICKABLE);

    hm_footer = tap_area(s_home, BB_UI_WIDTH, BB_UI_HEIGHT - FOOTER_Y, footer_click, NULL);
    hm_footer_text = label_new(hm_footer, &bb_font_12, COLOR_QUIET, "");
    lv_obj_set_size(hm_footer_text, BB_UI_WIDTH - 44, 16);
    lv_label_set_long_mode(hm_footer_text, LV_LABEL_LONG_DOT);
    hm_footer_more = label_new(hm_footer, &bb_font_12, COLOR_GOLD, ""); /* "+2": this many come after it */
    lv_obj_align(hm_footer_more, LV_ALIGN_RIGHT_MID, -12, 0);
    gold_line(hm_footer, 12, 0, BB_UI_WIDTH - 24);
    hm_footer_line = lv_obj_get_child(hm_footer, -1);
    footer_as_target(false);

    hm_ghost = panel(s_home, false);
    lv_obj_set_size(hm_ghost, BB_UI_WIDTH - 52, 44);
    lv_obj_set_style_bg_color(hm_ghost, COLOR_SHEEN, 0);
    lv_obj_set_style_border_width(hm_ghost, 1, 0);
    lv_obj_set_style_border_color(hm_ghost, COLOR_GOLD, 0);
    hm_ghost_logo = lv_obj_create(hm_ghost);
    lv_obj_set_size(hm_ghost_logo, 20, 20);
    lv_obj_set_style_bg_opa(hm_ghost_logo, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hm_ghost_logo, 0, 0);
    lv_obj_set_style_pad_all(hm_ghost_logo, 0, 0);
    lv_obj_remove_flag(hm_ghost_logo, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(hm_ghost_logo, LV_ALIGN_LEFT_MID, 12, 0);
    hm_ghost_name = label_new(hm_ghost, &bb_font_16b, COLOR_TEXT, "");
    lv_obj_align(hm_ghost_name, LV_ALIGN_LEFT_MID, 42, 0);
    lv_obj_add_flag(hm_ghost, LV_OBJ_FLAG_HIDDEN);
}

/* header line: only the state of the PC; the tile shows which system runs */
static void header_text(char *t, size_t n)
{
    const bb_pc_t *p = PC;
    switch (p->phase) {
    case BB_PHASE_COUNTDOWN: snprintf(t, n, T("Start in %d s", "Start in %d s"), bb_countdown_left_s(CORE, CUR)); return;
    case BB_PHASE_WAKING: snprintf(t, n, T("Weckt %s", "Waking %s"), p->name); return;
    case BB_PHASE_FETCHED: snprintf(t, n, T("%s startet", "%s starting"), p->name); return;
    default: break;
    }
    /* without an IP the box cannot check: then only the name */
    snprintf(t, n, p->power == BB_POWER_ON ? T("%s an", "%s on") : p->power == BB_POWER_OFF ? T("%s aus", "%s off") : p->ip[0] ? T("Suche %s", "Looking for %s") : "%s",
             p->name);
}

static void home_update(void)
{
    if (hm_rev != tiles_rev() && !hm_dragging) tiles_build();
    char t[64];
    header_text(t, sizeof t);
    if (several()) {
        size_t l = strlen(t);
        snprintf(t + l, sizeof t - l, " " LV_SYMBOL_DOWN);
    }
    lv_label_set_text(hm_status, t);
    lv_obj_set_width(hm_status, 108);
    lv_color_t pc = COLOR_MUTED;
    if (PC->phase != BB_PHASE_IDLE) pc = COLOR_GOLD;
    else if (PC->power == BB_POWER_ON) pc = COLOR_ON;
    lv_obj_set_style_bg_color(hm_dot, pc, 0);
    if (several()) lv_obj_add_flag(hm_pick, LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_remove_flag(hm_pick, LV_OBJ_FLAG_CLICKABLE);

    for (int i = 0; i < hm_n && i < PC->sys_n; i++) {
        bool running = PC->power == BB_POWER_ON && PC->running == i;
        bool next = PC->queue_n > 0 && PC->queue[0] == i && !running;
        if (hm_grid) {
            show(hm_subdot[i], running || next);
            lv_obj_set_style_bg_color(hm_subdot[i], running ? COLOR_ON : COLOR_GOLD_LIGHT, 0);
            continue;
        }
        int h = hm_h;
        bool has_line = running || next;
        if (next) {
            lv_label_set_text(hm_sub[i], T("als Nächstes", "up next"));
            lv_obj_set_style_text_color(hm_sub[i], COLOR_GOLD_LIGHT, 0);
            lv_obj_set_x(hm_sub[i], 68);
            lv_obj_add_flag(hm_subdot[i], LV_OBJ_FLAG_HIDDEN);
        } else if (running) {
            lv_label_set_text(hm_sub[i], T("läuft", "running"));
            lv_obj_set_style_text_color(hm_sub[i], COLOR_ON, 0);
            lv_obj_set_x(hm_sub[i], 78);
            lv_obj_remove_flag(hm_subdot[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(hm_subdot[i], LV_OBJ_FLAG_HIDDEN);
        }
        show(hm_sub[i], has_line);
        lv_obj_set_y(hm_name[i], !has_line ? (h - 22) / 2 : h >= 70 ? (h - 22) / 2 - 9 : 6);
    }

    if (!hm_dragging) {
        /* footer: always there, leads to the queue */
        if (PC->queue_n == 0) snprintf(t, sizeof t, "%s", T("Warteschlange leer", "Queue empty"));
        else snprintf(t, sizeof t, T("Nächstes: %s", "Next: %s"), bb_os_name(CORE, CUR, PC->queue[0]));
        lv_label_set_text(hm_footer_text, t);
        if (PC->queue_n > 1) lv_label_set_text_fmt(hm_footer_more, "+%d", PC->queue_n - 1);
        else lv_label_set_text(hm_footer_more, "");
        lv_obj_remove_flag(hm_footer, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ------------------------------------------------------------------ PCs */

static void pc_click(lv_event_t *e)
{
    bb_ui_pc((int)(intptr_t)lv_event_get_user_data(e));
    go_home();
}

static uint32_t pcs_rev(void)
{
    uint32_t h = (uint32_t)CORE->pc_n + s_logo_rev * 17u + CORE->settings.language;
    for (int i = 0; i < CORE->pc_n; i++) {
        const bb_pc_t *p = &CORE->pc[i];
        h = mix(h, p->name) + (p->hidden ? 7u : 0u);
        h = h * 31u + (uint32_t)p->power * 5u + (uint32_t)p->phase * 11u + (uint32_t)(p->running + 2) * 13u +
            (uint32_t)p->queue_n;
        if (p->queue_n) h = mix(h, p->sys[p->queue[0]].id);
        if (p->running >= 0 && p->running < p->sys_n) h = mix(h, p->sys[p->running].logo);
    }
    return h ? h : 1;
}

static void pcs_fill(void)
{
    lv_obj_clean(pc_list);
    lv_label_set_text(pc_title, "BootBox");
    for (int i = 0; i < CORE->pc_n; i++) {
        if (!bb_pc_visible(CORE, i)) continue; /* test PC */
        const bb_pc_t *p = &CORE->pc[i];
        lv_obj_t *k = panel(pc_list, true);
        lv_obj_set_size(k, LV_PCT(100), 64);
        lv_obj_add_event_cb(k, pc_click, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        bool on = p->power == BB_POWER_ON;
        lv_obj_t *pu = dot(k, 8, p->phase != BB_PHASE_IDLE ? COLOR_GOLD : on ? COLOR_ON : COLOR_MUTED);
        lv_obj_set_pos(pu, 12, 16);
        lv_obj_t *n = label_new(k, &bb_font_18b, COLOR_TEXT, p->name);
        lv_obj_set_pos(n, 28, 8);
        lv_obj_set_size(n, on && p->running >= 0 ? 88 : 124, 23);
        lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
        char u[48];
        if (p->phase != BB_PHASE_IDLE) bb_status_line(CORE, i, u, sizeof u);
        else if (on && p->running >= 0) snprintf(u, sizeof u, "%s", bb_os_name(CORE, i, p->running));
        else if (p->queue_n) snprintf(u, sizeof u, T("Nächstes: %s", "Next: %s"), bb_os_name(CORE, i, p->queue[0]));
        else snprintf(u, sizeof u, "%s", on ? T("an", "on") : p->power == BB_POWER_OFF ? T("aus", "off") : p->ip[0] ? "..." : "");
        lv_obj_t *ut = label_new(k, &bb_font_12, on ? COLOR_ON : COLOR_QUIET, u);
        lv_obj_set_pos(ut, 28, 36);
        lv_obj_set_size(ut, on && p->running >= 0 ? 88 : 124, 16);
        lv_label_set_long_mode(ut, LV_LABEL_LONG_DOT);
        if (on && p->running >= 0 && p->running < p->sys_n) {
            lv_obj_t *l = logo_new(k, &p->sys[p->running], 44);
            lv_obj_align(l, LV_ALIGN_RIGHT_MID, -10, 0);
        }
    }
    pc_rev = pcs_rev();
}

static void gear_pcs(lv_event_t *e)
{
    (void)e;
    bb_ui_page(BB_UI_PAGE_SETTINGS);
}

static void pcs_build(void)
{
    s_pcs = page_new();
    pc_title = label_new(s_pcs, &bb_font_16b, COLOR_TEXT, "BootBox");
    lv_obj_set_pos(pc_title, 14, 4);
    lv_obj_t *z = tap_area(s_pcs, 40, HEADER_H, gear_pcs, NULL);
    lv_obj_set_pos(z, BB_UI_WIDTH - 40, 0);
    lv_obj_center(label_new(z, &bb_font_14, COLOR_QUIET, LV_SYMBOL_SETTINGS));
    gold_line(s_pcs, 12, HEADER_H, BB_UI_WIDTH - 24);
    pc_list = lv_obj_create(s_pcs);
    lv_obj_set_size(pc_list, BB_UI_WIDTH - 2 * MARGIN, BB_UI_HEIGHT - TILES_Y0);
    lv_obj_set_pos(pc_list, MARGIN, TILES_Y0);
    lv_obj_set_style_bg_opa(pc_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(pc_list, 0, 0);
    lv_obj_set_style_pad_all(pc_list, 0, 0);
    lv_obj_set_style_pad_row(pc_list, 8, 0);
    lv_obj_set_flex_flow(pc_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(pc_list, LV_SCROLLBAR_MODE_OFF);
}

/* ------------------------------------------------------------------ Run */

static void rn_home(lv_timer_t *t)
{
    (void)t;
    rn_home_timer = NULL;
    if (s_active == BB_UI_PAGE_RUN && PC->phase == BB_PHASE_IDLE) go_home();
}

static void rn_button_cb(lv_event_t *e)
{
    (void)e;
    if (PC->phase == BB_PHASE_COUNTDOWN) bb_cancel(CORE, CUR);
    go_home();
}

static void run_build(void)
{
    s_run = page_new();
    rn_logo = lv_obj_create(s_run);
    lv_obj_set_size(rn_logo, 56, 56);
    lv_obj_set_style_bg_opa(rn_logo, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(rn_logo, 0, 0);
    lv_obj_set_style_pad_all(rn_logo, 0, 0);
    lv_obj_remove_flag(rn_logo, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(rn_logo, LV_ALIGN_TOP_MID, 0, 20);
    rn_name = label_new(s_run, &bb_font_22b, COLOR_TEXT, "");
    lv_obj_set_size(rn_name, BB_UI_WIDTH - 16, 28);
    lv_label_set_long_mode(rn_name, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(rn_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(rn_name, LV_ALIGN_TOP_MID, 0, 82);

    /* countdown ring without a number, a little thicker than before (3 px) */
    rn_arc = lv_arc_create(s_run);
    lv_obj_set_size(rn_arc, 116, 116);
    lv_obj_align(rn_arc, LV_ALIGN_TOP_MID, 0, 124);
    lv_arc_set_bg_angles(rn_arc, 0, 360);
    lv_arc_set_rotation(rn_arc, 270);
    lv_arc_set_range(rn_arc, 0, 1000);
    lv_obj_remove_style(rn_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(rn_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(rn_arc, RING_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_color(rn_arc, COLOR_SHEEN, LV_PART_MAIN);
    lv_obj_set_style_arc_width(rn_arc, RING_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(rn_arc, COLOR_GOLD, LV_PART_INDICATOR);

    rn_spinner = lv_spinner_create(s_run);
    lv_spinner_set_anim_params(rn_spinner, 1400, 80);
    lv_obj_set_size(rn_spinner, 116, 116);
    lv_obj_align(rn_spinner, LV_ALIGN_TOP_MID, 0, 124);
    lv_obj_set_style_arc_width(rn_spinner, RING_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_width(rn_spinner, RING_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(rn_spinner, COLOR_SHEEN, LV_PART_MAIN);
    lv_obj_set_style_arc_color(rn_spinner, COLOR_GOLD, LV_PART_INDICATOR);

    rn_line = label_new(s_run, &bb_font_14, COLOR_QUIET, "");
    lv_obj_set_size(rn_line, BB_UI_WIDTH - 16, 18);
    lv_label_set_long_mode(rn_line, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(rn_line, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(rn_line, LV_ALIGN_TOP_MID, 0, 250);

    rn_button = text_button(s_run, "", rn_button_cb);
    lv_obj_align(rn_button, LV_ALIGN_BOTTOM_MID, 0, -8);
    rn_button_text = lv_obj_get_child(rn_button, 0);
}

static void run_update(void)
{
    const bb_pc_t *p = PC;
    bb_os_t os = p->target;
    if (p->phase == BB_PHASE_IDLE && p->result == BB_RESULT_STARTED && p->running >= 0) os = p->running;
    if (bb_os_valid(CORE, CUR, os)) {
        char key[48];
        snprintf(key, sizeof key, "%d/%s/%lu", CUR, p->sys[os].id, (unsigned long)s_logo_rev);
        if (strcmp(key, rn_logo_key) != 0) {
            snprintf(rn_logo_key, sizeof rn_logo_key, "%s", key);
            lv_obj_clean(rn_logo);
            lv_obj_center(logo_new(rn_logo, &p->sys[os], 56));
        }
        lv_label_set_text(rn_name, p->sys[os].name);
    }
    bool countdown = p->phase == BB_PHASE_COUNTDOWN;
    bool running = p->phase == BB_PHASE_WAKING || p->phase == BB_PHASE_FETCHED;
    show(rn_spinner, running);
    show(rn_arc, !running);
    lv_obj_set_style_arc_color(rn_arc, COLOR_GOLD, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(rn_line, COLOR_QUIET, 0);

    char z[48];
    if (countdown) {
        int left_ms = (int)(p->countdown_end_ms - CORE->now_ms);
        int total_ms = CORE->settings.countdown_s * 1000;
        if (left_ms < 0) left_ms = 0;
        lv_arc_set_value(rn_arc, total_ms > 0 ? (int16_t)(left_ms * 1000 / total_ms) : 0);
        lv_label_set_text(rn_line, several() ? p->name : "");
        lv_label_set_text(rn_button_text, T("Abbrechen", "Cancel"));
        return;
    }
    lv_label_set_text(rn_button_text, T("Ausblenden", "Hide"));
    if (p->phase == BB_PHASE_WAKING) {
        snprintf(z, sizeof z, T("Weckt %s", "Waking %s"), p->name);
    } else if (p->phase == BB_PHASE_FETCHED) {
        snprintf(z, sizeof z, T("%s startet", "%s is starting"), p->name);
    } else if (p->result == BB_RESULT_NO_ANSWER) {
        lv_arc_set_value(rn_arc, 1000);
        lv_obj_set_style_arc_color(rn_arc, COLOR_ERROR, LV_PART_INDICATOR);
        snprintf(z, sizeof z, T("%s wacht nicht auf", "%s does not wake up"), p->name);
        lv_obj_set_style_text_color(rn_line, COLOR_ERROR, 0);
        lv_label_set_text(rn_button_text, T("Schließen", "Close"));
    } else {
        lv_arc_set_value(rn_arc, 1000);
        snprintf(z, sizeof z, T("%s startet", "%s is starting"), p->name);
    }
    lv_label_set_text(rn_line, z);
}

/* ------------------------------------------------------------------ Queue */

static uint32_t queue_rev(void)
{
    uint32_t h = (uint32_t)PC->queue_n + (uint32_t)CUR * 977u + hm_rev * 3u;
    for (int i = 0; i < PC->queue_n; i++) h = h * 7u + (uint32_t)PC->queue[i] + 1u;
    return h ? h : 1;
}

static void q_add_cb(lv_event_t *e)
{
    bb_os_t os = (bb_os_t)(intptr_t)lv_event_get_user_data(e);
    lv_obj_add_flag(q_menu, LV_OBJ_FLAG_HIDDEN);
    if (!bb_queue_append(CORE, CUR, os)) bb_ui_notice(T("Warteschlange ist voll", "Queue is full"));
    queue_fill();
    /* bring the new card and the next plus into view */
    lv_obj_update_layout(q_list);
    lv_obj_scroll_to_view(lv_obj_get_child(q_list, -1), LV_ANIM_OFF);
}

static void q_menu_open(lv_event_t *e)
{
    (void)e;
    lv_label_set_text_fmt(q_menu_title, T("Platz %d", "Position %d"), PC->queue_n + 1);
    lv_obj_clean(q_menu_list);
    /* up to 3 systems large cards, above that flat ones, so all 6 fit without scrolling */
    bool large = PC->sys_n <= 3;
    for (int i = 0; i < PC->sys_n; i++) {
        lv_obj_t *k = panel(q_menu_list, true);
        lv_obj_set_size(k, LV_PCT(100), large ? 60 : 42);
        lv_obj_t *l = logo_new(k, &PC->sys[i], large ? 44 : 20);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, large ? Q_LOGO_X : 14, 0);
        lv_obj_t *n = label_new(k, &bb_font_16b, COLOR_TEXT, PC->sys[i].name);
        lv_obj_set_size(n, BB_UI_WIDTH - 2 * MARGIN - (large ? Q_TEXT_X : 44) - 8, 20);
        lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, large ? Q_TEXT_X : 44, 0);
        lv_obj_add_event_cb(k, q_add_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_remove_flag(q_menu, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(q_menu);
}

static void q_offset(void *o, int32_t v) { lv_obj_set_style_translate_x((lv_obj_t *)o, v, 0); }

static void q_gone_done(lv_anim_t *a)
{
    int i = (int)(intptr_t)lv_anim_get_user_data(a);
    bb_queue_remove(CORE, CUR, i);
    queue_fill();
}

static void q_slide(lv_obj_t *z, int32_t from, int32_t to, int i, bool vanish)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, z);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, vanish ? 160 : 120);
    lv_anim_set_exec_cb(&a, q_offset);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (vanish) {
        lv_anim_set_user_data(&a, (void *)(intptr_t)i);
        lv_anim_set_completed_cb(&a, q_gone_done);
    }
    lv_anim_start(&a);
}

/* row: hold and drag to reorder, swipe horizontally to delete */
static void q_row_cb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t *z = lv_event_get_current_target(e);
    lv_indev_t *in = lv_indev_active();
    lv_point_t p = {0, 0};
    if (in) lv_indev_get_point(in, &p);
    int dx = p.x - q_press.x, dy = p.y - q_press.y;

    if (c == LV_EVENT_PRESSED) {
        q_press = p;
        q_swipe = -1;
    } else if (c == LV_EVENT_LONG_PRESSED) {
        if (q_swipe >= 0) return;
        q_drag_from = q_drag_to = i;
        lv_obj_remove_flag(q_list, LV_OBJ_FLAG_SCROLLABLE); /* the finger reorders now, it does not scroll */
        lv_obj_set_style_bg_color(z, COLOR_SHEEN, 0);
        lv_obj_set_style_border_width(z, 1, 0);
        lv_obj_set_style_border_color(z, COLOR_GOLD, 0);
    } else if (c == LV_EVENT_PRESSING) {
        if (q_drag_from >= 0) {
            lv_area_t a;
            lv_obj_get_coords(q_list, &a);
            /* scroll along at the edge, so position 8 can reach the top too */
            if (p.y > a.y2 - 28) lv_obj_scroll_by_bounded(q_list, 0, -8, LV_ANIM_OFF);
            else if (p.y < a.y1 + 28) lv_obj_scroll_by_bounded(q_list, 0, 8, LV_ANIM_OFF);
            int target = (p.y - a.y1 + lv_obj_get_scroll_y(q_list)) / Q_STEP;
            if (target < 0) target = 0;
            if (target >= PC->queue_n) target = PC->queue_n - 1;
            if (target != q_drag_to) {
                lv_obj_move_to_index(lv_obj_get_child(q_list, q_drag_to), target);
                q_drag_to = target;
            }
            return;
        }
        int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
        bool scrolling = in && lv_indev_get_scroll_obj(in) != NULL; /* vertical swipes scroll the list */
        if (q_swipe < 0 && !scrolling && adx > 10 && adx > ady) q_swipe = i;
        if (q_swipe == i) {
            lv_obj_set_style_translate_x(z, dx, 0);
            lv_obj_set_style_opa(z, (lv_opa_t)(adx >= 120 ? 80 : 255 - adx * 175 / 120), 0);
        }
    } else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        if (q_drag_from >= 0) {
            int from = q_drag_from, to = q_drag_to;
            q_drag_from = q_drag_to = -1;
            if (from != to) bb_queue_move(CORE, CUR, from, to);
            queue_fill();
        } else if (q_swipe == i) {
            q_swipe = -1;
            if (c == LV_EVENT_RELEASED && (dx > Q_SWIPE_OFF || dx < -Q_SWIPE_OFF)) {
                q_slide(z, dx, dx > 0 ? BB_UI_WIDTH : -BB_UI_WIDTH, i, true);
            } else {
                lv_obj_set_style_opa(z, LV_OPA_COVER, 0);
                q_slide(z, dx, 0, i, false);
            }
        }
    }
}

static lv_obj_t *q_card_new(void)
{
    lv_obj_t *z = panel(q_list, true);
    lv_obj_set_size(z, LV_PCT(100), Q_CARD_H);
    lv_obj_remove_flag(z, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
    return z;
}

static void queue_build(void)
{
    s_queue = page_new();
    q_title = header(s_queue);

    /* scrollable as soon as there are more cards than fit on the screen */
    q_list = lv_obj_create(s_queue);
    lv_obj_set_size(q_list, BB_UI_WIDTH - 2 * MARGIN, Q_LIST_H);
    lv_obj_set_pos(q_list, MARGIN, Q_LIST_Y);
    lv_obj_set_style_bg_opa(q_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(q_list, 0, 0);
    lv_obj_set_style_radius(q_list, 0, 0);
    lv_obj_set_style_pad_all(q_list, 0, 0);
    lv_obj_set_style_pad_bottom(q_list, Q_GAP, 0);
    lv_obj_set_style_pad_row(q_list, Q_GAP, 0);
    lv_obj_set_flex_flow(q_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(q_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(q_list, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_style_width(q_list, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(q_list, 0, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(q_list, COLOR_GOLD_DEEP, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(q_list, LV_OPA_COVER, LV_PART_SCROLLBAR);

    q_help = label_new(s_queue, &bb_font_12, COLOR_MUTED, "");
    lv_obj_set_width(q_help, BB_UI_WIDTH - 24);
    lv_label_set_long_mode(q_help, LV_LABEL_LONG_WRAP);
    lv_obj_align(q_help, LV_ALIGN_BOTTOM_LEFT, 12, -10);

    q_menu = lv_obj_create(s_queue);
    lv_obj_set_size(q_menu, BB_UI_WIDTH, BB_UI_HEIGHT - HEADER_H - 1);
    lv_obj_set_pos(q_menu, 0, HEADER_H + 1);
    lv_obj_set_style_bg_color(q_menu, COLOR_BLACK, 0);
    lv_obj_set_style_bg_opa(q_menu, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(q_menu, 0, 0);
    lv_obj_set_style_radius(q_menu, 0, 0);
    lv_obj_set_style_pad_all(q_menu, 0, 0);
    lv_obj_remove_flag(q_menu, LV_OBJ_FLAG_SCROLLABLE);
    q_menu_title = label_new(q_menu, &bb_font_12, COLOR_QUIET, "");
    lv_obj_set_pos(q_menu_title, 12, 12);
    q_menu_list = lv_obj_create(q_menu);
    lv_obj_set_size(q_menu_list, BB_UI_WIDTH - 2 * MARGIN, BB_UI_HEIGHT - HEADER_H - 1 - 36);
    lv_obj_set_pos(q_menu_list, MARGIN, 36);
    lv_obj_set_style_bg_opa(q_menu_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(q_menu_list, 0, 0);
    lv_obj_set_style_pad_all(q_menu_list, 0, 0);
    lv_obj_set_style_pad_row(q_menu_list, 6, 0);
    lv_obj_set_flex_flow(q_menu_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(q_menu_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(q_menu, LV_OBJ_FLAG_HIDDEN);
}

static void queue_fill(void)
{
    lv_obj_clean(q_list);
    q_drag_from = q_drag_to = q_swipe = -1;
    q_rev = queue_rev();
    if (several()) lv_label_set_text_fmt(q_title, "%s", PC->name);
    else lv_label_set_text(q_title, T("Warteschlange", "Queue"));
    lv_obj_add_flag(q_list, LV_OBJ_FLAG_SCROLLABLE);
    int cards = PC->queue_n + (PC->queue_n < BB_QUEUE_MAX ? 1 : 0);
    for (int i = 0; i < PC->queue_n; i++) {
        bb_os_t os = PC->queue[i];
        lv_obj_t *z = q_card_new();
        void *ud = (void *)(intptr_t)i;
        lv_obj_add_event_cb(z, q_row_cb, LV_EVENT_PRESSED, ud);
        lv_obj_add_event_cb(z, q_row_cb, LV_EVENT_LONG_PRESSED, ud);
        lv_obj_add_event_cb(z, q_row_cb, LV_EVENT_PRESSING, ud);
        lv_obj_add_event_cb(z, q_row_cb, LV_EVENT_RELEASED, ud);
        lv_obj_add_event_cb(z, q_row_cb, LV_EVENT_PRESS_LOST, ud);
        lv_obj_t *l = logo_new(z, &PC->sys[os], 44);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, Q_LOGO_X, 0);
        lv_obj_t *t = label_new(z, &bb_font_18b, COLOR_TEXT, PC->sys[os].name);
        lv_obj_set_size(t, BB_UI_WIDTH - 2 * MARGIN - Q_TEXT_X - 6, 23);
        lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(t, Q_TEXT_X, 11);
        char sub[32];
        if (i == 0) snprintf(sub, sizeof sub, "%s", T("nächster Start", "next start"));
        else snprintf(sub, sizeof sub, T("Platz %d", "Position %d"), i + 1);
        lv_obj_t *u = label_new(z, &bb_font_12, i == 0 ? COLOR_GOLD_LIGHT : COLOR_QUIET, sub);
        lv_obj_set_size(u, BB_UI_WIDTH - 2 * MARGIN - Q_TEXT_X - 6, 16);
        lv_label_set_long_mode(u, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(u, Q_TEXT_X, 37);
    }
    if (PC->queue_n < BB_QUEUE_MAX) {
        lv_obj_t *z = q_card_new();
        lv_obj_set_style_bg_opa(z, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(z, LV_OPA_COVER, LV_STATE_PRESSED);
        lv_obj_set_style_border_width(z, 1, 0);
        lv_obj_set_style_border_color(z, COLOR_EDGE, 0);
        lv_obj_add_event_cb(z, q_menu_open, LV_EVENT_CLICKED, NULL);
        /* plus and text as one centred group, like a button */
        lv_obj_t *g = lv_obj_create(z);
        lv_obj_set_size(g, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_opa(g, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(g, 0, 0);
        lv_obj_set_style_pad_all(g, 0, 0);
        lv_obj_set_style_pad_column(g, 10, 0);
        lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(g, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_remove_flag(g, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(g, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_center(g);
        label_new(g, &bb_font_16b, COLOR_GOLD, LV_SYMBOL_PLUS);
        char t[32];
        snprintf(t, sizeof t, T("Platz %d", "Position %d"), PC->queue_n + 1);
        label_new(g, &bb_font_18b, COLOR_GOLD, t);
    }
    /* explanation only while there is room */
    if (cards * Q_STEP < Q_LIST_H - 56) {
        if (PC->queue_n == 0) {
            lv_label_set_text_fmt(q_help, T("Jeder Start von %s nimmt Platz 1. Leer: %s.", "Every start of %s takes position 1. Empty: %s."),
                                  PC->name, bb_os_name(CORE, CUR, PC->default_os));
        } else {
            lv_label_set_text(q_help, T("Halten und ziehen sortiert um, zur Seite wischen löscht.",
                                          "Hold and drag to reorder, swipe sideways to delete."));
        }
        show(q_help, true);
        lv_obj_move_foreground(q_help);
    } else {
        show(q_help, false);
    }
}

/* ------------------------------------------------------------------ Settings (one page) */

static void se_default_cb(lv_event_t *e)
{
    bb_os_t os = (bb_os_t)(intptr_t)lv_event_get_user_data(e);
    bb_set_systems(CORE, CUR, PC->sys, PC->sys_n, os);
    settings_fill();
}

static void se_brightness_cb(lv_event_t *e)
{
    bb_settings_t n = CORE->settings;
    n.brightness = (uint8_t)lv_slider_get_value(lv_event_get_target(e));
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) bb_set_settings(CORE, &n);
    else CORE->settings.brightness = n.brightness;
    if (PLAT.brightness) PLAT.brightness(n.brightness);
}

static void se_lang_cb(lv_event_t *e)
{
    bb_settings_t n = CORE->settings;
    n.language = (uint8_t)(intptr_t)lv_event_get_user_data(e);
    bb_set_settings(CORE, &n);
    texts_set();
    settings_fill();
}

static void se_wifi_cb(lv_event_t *e)
{
    (void)e;
    bb_ui_show_setup();
}

static lv_obj_t *se_title(const char *t)
{
    lv_obj_t *l = label_new(se_content, &bb_font_12, COLOR_QUIET, t);
    lv_obj_set_style_pad_top(l, 6, 0);
    return l;
}

static void settings_build(void)
{
    s_settings = page_new();
    se_header_title = header(s_settings);
    /* content as a column, scrolls when 6 systems make the choice two rows high */
    se_content = lv_obj_create(s_settings);
    lv_obj_set_size(se_content, BB_UI_WIDTH, BB_UI_HEIGHT - HEADER_H - 2);
    lv_obj_set_pos(se_content, 0, HEADER_H + 2);
    lv_obj_set_style_bg_opa(se_content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(se_content, 0, 0);
    lv_obj_set_style_radius(se_content, 0, 0);
    lv_obj_set_style_pad_hor(se_content, MARGIN, 0);
    lv_obj_set_style_pad_ver(se_content, 6, 0);
    lv_obj_set_style_pad_row(se_content, 6, 0);
    lv_obj_set_flex_flow(se_content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(se_content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(se_content, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_style_width(se_content, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(se_content, COLOR_GOLD_DEEP, LV_PART_SCROLLBAR);

    se_title_default = se_title("");
    se_default_box = lv_obj_create(se_content);
    lv_obj_set_size(se_default_box, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(se_default_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(se_default_box, 0, 0);
    lv_obj_set_style_pad_all(se_default_box, 0, 0);
    lv_obj_set_style_pad_gap(se_default_box, 6, 0);
    lv_obj_set_flex_flow(se_default_box, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_remove_flag(se_default_box, LV_OBJ_FLAG_SCROLLABLE);

    se_title_brightness = se_title("");
    se_brightness = lv_slider_create(se_content);
    lv_obj_set_width(se_brightness, BB_UI_WIDTH - 40);
    lv_obj_set_style_margin_left(se_brightness, 12, 0);
    lv_obj_set_style_margin_ver(se_brightness, 8, 0);
    lv_slider_set_range(se_brightness, 5, 100);
    lv_obj_set_style_bg_color(se_brightness, COLOR_SHEEN, LV_PART_MAIN);
    lv_obj_set_style_bg_color(se_brightness, COLOR_GOLD, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(se_brightness, COLOR_GOLD_LIGHT, LV_PART_KNOB);
    lv_obj_set_style_height(se_brightness, 4, LV_PART_MAIN);
    lv_obj_set_style_pad_all(se_brightness, 6, LV_PART_KNOB);
    lv_obj_add_event_cb(se_brightness, se_brightness_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(se_brightness, se_brightness_cb, LV_EVENT_RELEASED, NULL);

    se_title_lang = se_title("");
    lv_obj_t *sp = lv_obj_create(se_content);
    lv_obj_set_size(sp, LV_PCT(100), 34);
    lv_obj_set_style_bg_opa(sp, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(sp, 0, 0);
    lv_obj_set_style_pad_all(sp, 0, 0);
    lv_obj_remove_flag(sp, LV_OBJ_FLAG_SCROLLABLE);
    const char *langs[2] = {"Deutsch", "English"};
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = tap_area(sp, 74, 32, se_lang_cb, (void *)(intptr_t)i);
        lv_obj_set_pos(b, i * 80, 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_border_color(b, COLOR_EDGE, 0);
        lv_obj_set_style_border_color(b, COLOR_GOLD, LV_STATE_CHECKED);
        lv_obj_t *l = label_new(b, &bb_font_14, COLOR_TEXT, langs[i]);
        lv_obj_center(l);
        se_lang[i] = b;
    }

    lv_obj_t *w = outline_button(se_content, "", se_wifi_cb);
    lv_obj_set_style_margin_top(w, 6, 0);
    se_wifi_text = lv_obj_get_child(w, 0);

    se_title_web = se_title("");
    lv_obj_t *row = lv_obj_create(se_content);
    lv_obj_set_size(row, LV_PCT(100), 66);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    se_web = label_new(row, &bb_font_12, COLOR_TEXT, "");
    lv_obj_set_width(se_web, 84);
    lv_label_set_long_mode(se_web, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(se_web, 4, 0);
    lv_obj_t *frame = lv_obj_create(row);
    lv_obj_set_size(frame, 64, 64);
    lv_obj_align(frame, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(frame, COLOR_TEXT, 0);
    lv_obj_set_style_border_width(frame, 0, 0);
    lv_obj_set_style_radius(frame, 4, 0);
    lv_obj_set_style_pad_all(frame, 0, 0);
    lv_obj_remove_flag(frame, LV_OBJ_FLAG_SCROLLABLE);
    se_qr = lv_qrcode_create(frame);
    lv_qrcode_set_size(se_qr, 58);
    lv_qrcode_set_dark_color(se_qr, COLOR_BLACK);
    lv_qrcode_set_light_color(se_qr, COLOR_TEXT);
    lv_obj_center(se_qr);
}

static void settings_fill(void)
{
    if (several()) lv_label_set_text_fmt(se_title_default, T("%s: Einschaltknopf startet", "%s: power button starts"), PC->name);
    else lv_label_set_text(se_title_default, T("Einschaltknopf startet", "Power button starts"));
    lv_obj_clean(se_default_box);
    for (int i = 0; i < PC->sys_n; i++) {
        lv_obj_t *k = panel(se_default_box, true);
        lv_obj_set_size(k, 48, 52);
        lv_obj_set_style_border_color(k, COLOR_GOLD, LV_STATE_CHECKED);
        lv_obj_set_style_border_width(k, 2, LV_STATE_CHECKED);
        lv_obj_center(logo_new(k, &PC->sys[i], 44));
        lv_obj_add_event_cb(k, se_default_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        if (i == PC->default_os) lv_obj_add_state(k, LV_STATE_CHECKED);
    }
    lv_slider_set_value(se_brightness, CORE->settings.brightness, LV_ANIM_OFF);
    for (int i = 0; i < 2; i++) {
        if (i == CORE->settings.language) lv_obj_add_state(se_lang[i], LV_STATE_CHECKED);
        else lv_obj_remove_state(se_lang[i], LV_STATE_CHECKED);
    }
    char ssid[33] = "", ip[20] = "", url[40];
    int rssi = 0;
    if (PLAT.wifi_info) PLAT.wifi_info(ssid, sizeof ssid, ip, sizeof ip, &rssi);
    if (ip[0]) {
        snprintf(url, sizeof url, "http://%s", ip);
        lv_label_set_text(se_web, ip);
        lv_qrcode_update(se_qr, url, strlen(url));
        show(lv_obj_get_parent(se_qr), true);
    } else {
        lv_label_set_text(se_web, T("kein WLAN", "no Wi-Fi"));
        show(lv_obj_get_parent(se_qr), false);
    }
}

/* ------------------------------------------------------------------ Wi-Fi setup */

static void su_keyboard_cb(lv_event_t *e)
{
    (void)e;
    bb_ui_page(BB_UI_PAGE_KEYBOARD);
    int n = PLAT.wifi_scan ? PLAT.wifi_scan(kb_network_list, 12) : 0;
    lv_dropdown_clear_options(kb_networks);
    for (int i = 0; i < n; i++) lv_dropdown_add_option(kb_networks, kb_network_list[i].ssid, LV_DROPDOWN_POS_LAST);
    if (n == 0) lv_dropdown_add_option(kb_networks, T("kein Netz gefunden", "no network found"), 0);
    lv_dropdown_set_selected(kb_networks, 0);
}

void bb_ui_show_setup(void)
{
    if (PLAT.setup_start) PLAT.setup_start();
    const char *ap = PLAT.ap_name ? PLAT.ap_name() : "BootBox";
    char qr[80];
    snprintf(qr, sizeof qr, "WIFI:T:nopass;S:%s;;", ap);
    lv_qrcode_update(su_qr, qr, strlen(qr));
    lv_label_set_text_fmt(su_text,
                          T("Mit dem Handy scannen, der Einrichtungsassistent öffnet sich.\nNetz: %s",
                            "Scan with your phone, the setup assistant opens.\nNetwork: %s"),
                          ap);
    bb_ui_page(BB_UI_PAGE_SETUP);
}

static void setup_build(void)
{
    s_setup = page_new();
    su_title = header(s_setup);
    lv_obj_t *frame = lv_obj_create(s_setup);
    lv_obj_set_size(frame, 128, 128);
    lv_obj_align(frame, LV_ALIGN_TOP_MID, 0, HEADER_H + 12);
    lv_obj_set_style_bg_color(frame, COLOR_TEXT, 0);
    lv_obj_set_style_border_width(frame, 0, 0);
    lv_obj_set_style_radius(frame, 6, 0);
    lv_obj_set_style_pad_all(frame, 0, 0);
    lv_obj_remove_flag(frame, LV_OBJ_FLAG_SCROLLABLE);
    su_qr = lv_qrcode_create(frame);
    lv_qrcode_set_size(su_qr, 116);
    lv_qrcode_set_dark_color(su_qr, COLOR_BLACK);
    lv_qrcode_set_light_color(su_qr, COLOR_TEXT);
    lv_obj_center(su_qr);
    su_text = label_new(s_setup, &bb_font_12, COLOR_QUIET, "");
    lv_obj_set_width(su_text, BB_UI_WIDTH - 24);
    lv_label_set_long_mode(su_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(su_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(su_text, LV_ALIGN_TOP_MID, 0, HEADER_H + 152);
    lv_obj_t *k = text_button(s_setup, "", su_keyboard_cb);
    lv_obj_align(k, LV_ALIGN_BOTTOM_MID, 0, -8);
    su_button_text = lv_obj_get_child(k, 0);
}

static void kb_done_cb(lv_event_t *e)
{
    (void)e;
    lv_dropdown_get_selected_str(kb_networks, kb_ssid, sizeof kb_ssid);
    const char *pw = lv_textarea_get_text(kb_field);
    if (PLAT.wifi_connect && kb_ssid[0]) PLAT.wifi_connect(kb_ssid, pw);
    bb_ui_notice(T("Verbinde ...", "Connecting ..."));
    go_home();
}

static const char *const KB_LOWER[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
                                       "q", "w", "e", "r", "t", "z", "u", "i", "o", "p", "\n",
                                       "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
                                       "Aa", "y", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
                                       "#+", "-", " ", ".", LV_SYMBOL_OK, ""};
static const char *const KB_UPPER[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
                                       "Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "\n",
                                       "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
                                       "Aa", "Y", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
                                       "#+", "_", " ", "@", LV_SYMBOL_OK, ""};
static const char *const KB_SYMBOLS[] = {"!", "\"", "#", "$", "%", "&", "/", "(", ")", "=", "\n",
                                         "?", "+", "*", "~", "'", "<", ">", "|", "\\", "^", "\n",
                                         "{", "}", "[", "]", ":", ";", ",", "€", "§", "\n",
                                         "Aa", "ä", "ö", "ü", "ß", "Ä", "Ö", "Ü", LV_SYMBOL_BACKSPACE, "\n",
                                         "Aa", "`", " ", "°", LV_SYMBOL_OK, ""};
static const lv_buttonmatrix_ctrl_t KB_CTRL[] = {
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    2, 2, 2, 2, 2, 2, 2, 2, 2,
    LV_BUTTONMATRIX_CTRL_CHECKED | 3, 2, 2, 2, 2, 2, 2, 2, 3,
    LV_BUTTONMATRIX_CTRL_CHECKED | 3, 2, 6, 2, LV_BUTTONMATRIX_CTRL_CHECKED | 3};

static void kb_cb(lv_event_t *e)
{
    lv_obj_t *kb = lv_event_get_target(e);
    const char *t = lv_buttonmatrix_get_button_text(kb, lv_buttonmatrix_get_selected_button(kb));
    if (!t) return;
    if (strcmp(t, "Aa") == 0) {
        lv_keyboard_set_mode(kb, lv_keyboard_get_mode(kb) == LV_KEYBOARD_MODE_USER_1 ? LV_KEYBOARD_MODE_USER_2
                                                                                    : LV_KEYBOARD_MODE_USER_1);
        return;
    }
    if (strcmp(t, "#+") == 0) {
        lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_USER_3);
        return;
    }
    lv_keyboard_def_event_cb(e);
}

static void keyboard_build(void)
{
    s_keyboard = page_new();
    kb_title = header(s_keyboard);
    kb_networks = lv_dropdown_create(s_keyboard);
    lv_obj_set_size(kb_networks, BB_UI_WIDTH - 2 * MARGIN, 32);
    lv_obj_set_pos(kb_networks, MARGIN, HEADER_H + 8);
    lv_obj_set_style_bg_color(kb_networks, COLOR_ONYX, 0);
    lv_obj_set_style_border_width(kb_networks, 0, 0);
    lv_obj_set_style_text_color(kb_networks, COLOR_TEXT, 0);
    lv_obj_set_style_text_font(kb_networks, &bb_font_14, 0);
    lv_obj_set_style_pad_ver(kb_networks, 6, 0);
    lv_obj_t *dl = lv_dropdown_get_list(kb_networks);
    lv_obj_set_style_bg_color(dl, COLOR_ONYX, 0);
    lv_obj_set_style_text_color(dl, COLOR_TEXT, 0);
    lv_obj_set_style_text_font(dl, &bb_font_14, 0);
    lv_obj_set_style_border_color(dl, COLOR_GOLD, 0);
    lv_obj_set_style_bg_color(dl, COLOR_SHEEN, LV_PART_SELECTED | LV_STATE_CHECKED);

    kb_field = lv_textarea_create(s_keyboard);
    lv_obj_set_size(kb_field, BB_UI_WIDTH - 2 * MARGIN, 36);
    lv_obj_set_pos(kb_field, MARGIN, HEADER_H + 46);
    lv_textarea_set_one_line(kb_field, true);
    lv_obj_set_style_bg_color(kb_field, COLOR_ONYX, 0);
    lv_obj_set_style_border_width(kb_field, 1, 0);
    lv_obj_set_style_border_color(kb_field, COLOR_GOLD, 0);
    lv_obj_set_style_text_color(kb_field, COLOR_TEXT, 0);
    lv_obj_set_style_text_font(kb_field, &bb_font_14, 0);
    lv_obj_set_style_text_color(kb_field, COLOR_MUTED, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_add_state(kb_field, LV_STATE_FOCUSED);

    kb_keyboard = lv_keyboard_create(s_keyboard);
    lv_obj_set_size(kb_keyboard, BB_UI_WIDTH, 196);
    lv_obj_align(kb_keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_map(kb_keyboard, LV_KEYBOARD_MODE_USER_1, KB_LOWER, KB_CTRL);
    lv_keyboard_set_map(kb_keyboard, LV_KEYBOARD_MODE_USER_2, KB_UPPER, KB_CTRL);
    lv_keyboard_set_map(kb_keyboard, LV_KEYBOARD_MODE_USER_3, KB_SYMBOLS, KB_CTRL);
    lv_keyboard_set_mode(kb_keyboard, LV_KEYBOARD_MODE_USER_1);
    lv_keyboard_set_textarea(kb_keyboard, kb_field);
    lv_obj_remove_event_cb(kb_keyboard, lv_keyboard_def_event_cb);
    lv_obj_add_event_cb(kb_keyboard, kb_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(kb_keyboard, kb_done_cb, LV_EVENT_READY, NULL);
    lv_obj_set_style_bg_color(kb_keyboard, COLOR_BLACK, 0);
    lv_obj_set_style_pad_all(kb_keyboard, 2, 0);
    lv_obj_set_style_pad_gap(kb_keyboard, 2, 0);
    lv_obj_set_style_border_width(kb_keyboard, 0, 0);
    lv_obj_set_style_bg_color(kb_keyboard, COLOR_ONYX, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb_keyboard, COLOR_SHEEN, LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(kb_keyboard, COLOR_GOLD_DEEP, LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_text_color(kb_keyboard, COLOR_TEXT, LV_PART_ITEMS);
    lv_obj_set_style_text_font(kb_keyboard, &bb_font_14, LV_PART_ITEMS);
    lv_obj_set_style_radius(kb_keyboard, 3, LV_PART_ITEMS);
    lv_obj_set_style_border_width(kb_keyboard, 0, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(kb_keyboard, 0, LV_PART_ITEMS);
}

/* fixed texts of the pages in the configured language */
static void texts_set(void)
{
    lv_label_set_text(se_header_title, T("Einstellungen", "Settings"));
    lv_label_set_text(se_title_brightness, T("Helligkeit", "Brightness"));
    lv_label_set_text(se_title_lang, T("Sprache", "Language"));
    lv_label_set_text(se_wifi_text, T("WLAN einrichten", "Set up Wi-Fi"));
    lv_label_set_text(se_title_web, T("Im Browser:", "In the browser:"));
    lv_label_set_text(su_title, T("WLAN", "Wi-Fi"));
    lv_label_set_text(su_button_text, T("Hier eintippen", "Type it here"));
    lv_label_set_text(kb_title, T("WLAN", "Wi-Fi"));
    lv_textarea_set_placeholder_text(kb_field, T("Passwort", "Password"));
    hm_rev = 0;
    pc_rev = 0;
    q_rev = 0;
}

/* ------------------------------------------------------------------ Update */

void bb_ui_logos_changed(void)
{
    s_logo_rev++;
    rn_logo_key[0] = 0;
    bb_ui_update();
}

void bb_ui_language_changed(void)
{
    texts_set();
    if (s_active == BB_UI_PAGE_SETTINGS) settings_fill();
    if (s_active == BB_UI_PAGE_QUEUE) queue_fill();
    if (s_active == BB_UI_PAGE_PCS) pcs_fill();
    bb_ui_update();
}

void bb_ui_update(void)
{
    if (!CORE) return;
    if (CUR >= CORE->pc_n || !bb_pc_visible(CORE, CUR)) bb_ui_pc(bb_first_visible(CORE));
    if (saver_active) saver_text();
    /* A new run (also from the web, MCP or the queue) brings the run page to the front, with several PCs for
       the PC that is starting */
    for (int i = 0; i < CORE->pc_n; i++) {
        bb_phase_t ph = CORE->pc[i].phase;
        if (ph == rn_phase[i]) continue;
        bool fresh = rn_phase[i] == BB_PHASE_IDLE && ph != BB_PHASE_IDLE;
        rn_phase[i] = ph;
        if (!fresh || !bb_pc_visible(CORE, i)) continue; /* a test PC brings nothing to the front */
        display_wake();
        lv_display_trigger_activity(NULL);
        if (s_active != BB_UI_PAGE_SETUP && s_active != BB_UI_PAGE_KEYBOARD && ph != BB_PHASE_FETCHED &&
            (s_active != BB_UI_PAGE_RUN || PC->phase == BB_PHASE_IDLE)) {
            bb_ui_pc(i);
            bb_ui_page(BB_UI_PAGE_RUN);
            return;
        }
    }
    for (int i = 0; i < CORE->pc_n; i++) {
        if (CORE->pc[i].result_seq == rn_result_seq[i]) continue;
        rn_result_seq[i] = CORE->pc[i].result_seq;
        lv_display_trigger_activity(NULL); /* the result stays visible until the screensaver timeout */
        if (i == CUR && s_active == BB_UI_PAGE_RUN && PC->phase == BB_PHASE_IDLE) {
            /* started: show briefly, then back by itself; an error stays */
            uint32_t ms = PC->result == BB_RESULT_NO_ANSWER ? 30000 : PC->result == BB_RESULT_CANCELLED ? 1 : 1500;
            if (rn_home_timer) lv_timer_delete(rn_home_timer);
            rn_home_timer = lv_timer_create(rn_home, ms, NULL);
            lv_timer_set_repeat_count(rn_home_timer, 1);
        }
    }
    switch (s_active) {
    case BB_UI_PAGE_HOME: home_update(); break;
    case BB_UI_PAGE_RUN: run_update(); break;
    case BB_UI_PAGE_PCS:
        if (!several()) go_home();
        else if (pc_rev != pcs_rev()) pcs_fill();
        break;
    case BB_UI_PAGE_QUEUE:
        /* changed from outside (web, MCP, tile): redraw, unless the finger is on it right now */
        if (q_rev != queue_rev() && q_drag_from < 0 && q_swipe < 0) queue_fill();
        break;
    default: break;
    }
}

/* ------------------------------------------------------------------ Start-up animation */

/* Transparent layer over the splash: a touch skips the splash and reaches nothing underneath */
static lv_obj_t *splash_shield;

static void splash_shield_cb(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (in) lv_indev_wait_release(in); /* the rest of this touch must not click the home page */
    (void)e;
    bb_splash_skip();
}

static void splash_done(void *ctx)
{
    (void)ctx;
    if (splash_shield) {
        lv_obj_delete_async(splash_shield);
        splash_shield = NULL;
    }
    lv_display_trigger_activity(NULL); /* the screensaver counts from the end of the splash */
    bb_ui_update();
}

static void splash_start(void)
{
    bb_splash_play(lv_layer_top(), splash_done, NULL);
    if (!bb_splash_running()) return; /* finished at once */
    splash_shield = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(splash_shield);
    lv_obj_set_size(splash_shield, BB_UI_WIDTH, BB_UI_HEIGHT);
    lv_obj_set_pos(splash_shield, 0, 0);
    lv_obj_add_flag(splash_shield, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(splash_shield, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(splash_shield, splash_shield_cb, LV_EVENT_PRESSED, NULL);
}

/* ------------------------------------------------------------------ Start */

void bb_ui_start(bb_t *core, const bb_ui_platform_t *p)
{
    CORE = core;
    if (p) PLAT = *p;
    for (int i = 0; i < BB_PC_MAX; i++) {
        rn_result_seq[i] = core->pc[i].result_seq;
        rn_phase[i] = core->pc[i].phase;
    }

    lv_display_t *d = lv_display_get_default();
    lv_theme_t *th = lv_theme_default_init(d, COLOR_GOLD, COLOR_GOLD_DEEP, true, &bb_font_14);
    lv_display_set_theme(d, th);

    home_build();
    run_build();
    queue_build();
    settings_build();
    setup_build();
    keyboard_build();
    pcs_build();

    notice = lv_obj_create(lv_layer_top());
    lv_obj_set_size(notice, BB_UI_WIDTH - 2 * MARGIN, LV_SIZE_CONTENT);
    lv_obj_align(notice, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_set_style_bg_color(notice, COLOR_SHEEN, 0);
    lv_obj_set_style_border_width(notice, 0, 0);
    lv_obj_set_style_radius(notice, 8, 0);
    lv_obj_set_style_pad_all(notice, 8, 0);
    lv_obj_remove_flag(notice, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *ht = label_new(notice, &bb_font_12, COLOR_TEXT, "");
    lv_obj_set_width(ht, LV_PCT(100));
    lv_label_set_long_mode(ht, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(ht, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_flag(notice, LV_OBJ_FLAG_HIDDEN);

    /* screensaver: logo, name, state of the first PC; catches the first tap */
    saver = lv_obj_create(lv_layer_top());
    lv_obj_set_size(saver, BB_UI_WIDTH, BB_UI_HEIGHT);
    lv_obj_set_pos(saver, 0, 0);
    lv_obj_set_style_bg_color(saver, COLOR_BLACK, 0);
    lv_obj_set_style_bg_opa(saver, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(saver, 0, 0);
    lv_obj_set_style_radius(saver, 0, 0);
    lv_obj_set_style_pad_all(saver, 0, 0);
    lv_obj_remove_flag(saver, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(saver, saver_cb, LV_EVENT_RELEASED, NULL); /* also after a swipe */
    saver_group = lv_obj_create(saver);
    lv_obj_set_size(saver_group, 140, 170);
    lv_obj_set_style_bg_opa(saver_group, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(saver_group, 0, 0);
    lv_obj_set_style_pad_all(saver_group, 0, 0);
    lv_obj_remove_flag(saver_group, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(saver_group, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *brand = lv_image_create(saver_group);
    lv_image_set_src(brand, &bb_brand_96);
    lv_obj_align(brand, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t *word = label_new(saver_group, &bb_font_22b, COLOR_TEXT, "BootBox");
    lv_obj_align(word, LV_ALIGN_TOP_MID, 0, 108);
    saver_status = label_new(saver_group, &bb_font_12, COLOR_MUTED, "");
    lv_obj_set_width(saver_status, 140);
    lv_obj_set_style_text_align(saver_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(saver_status, LV_LABEL_LONG_DOT);
    lv_obj_align(saver_status, LV_ALIGN_TOP_MID, 0, 142);
    lv_obj_add_flag(saver, LV_OBJ_FLAG_HIDDEN);

    lv_timer_create(awake_timer_cb, 1000, NULL);
    lv_timer_create(saver_wander, 30000, NULL);
    texts_set();

    if (PLAT.brightness) PLAT.brightness(CORE->settings.brightness);
    /* after the start as after the screensaver: home page of the first PC, the header leads to the others */
    CUR = bb_first_visible(CORE);
    s_active = BB_UI_PAGE_HOME;
    lv_screen_load(page_obj(s_active));
    bb_ui_update();
    /* the splash covers the home page and ends on it */
    splash_start();
}
