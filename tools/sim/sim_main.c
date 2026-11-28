/*
 * BootBox simulator without a window: the same UI and the same core as the firmware,
 * a virtual finger plays through the flows, every image is saved as PPM (tools/sim/images.py turns them into PNG).
 * Usage: bootbox_sim <output folder>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bb_core.h"
#include "bb_splash.h"
#include "bb_ui.h"
#include "lvgl.h"

#define B BB_UI_WIDTH
#define H BB_UI_HEIGHT

static uint16_t frame[B * H];
static uint16_t buffer[B * H];
static uint32_t time_ms = 0;
static lv_point_t finger = {0, 0};
static bool pressed = false;
static const char *outdir = ".";
static int wakes = 0;
static int brightness = 100;

static bb_t core;

static uint32_t tick_cb(void) { return time_ms; }

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *q = (const uint16_t *)px;
    int w = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2; y++) {
        memcpy(&frame[y * B + a->x1], &q[(y - a->y1) * w], (size_t)w * 2);
    }
    lv_display_flush_ready(d);
}

static void finger_cb(lv_indev_t *in, lv_indev_data_t *data)
{
    (void)in;
    data->point = finger;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* fast-forward time: LVGL every 5 ms, the core every 100 ms */
static void wait(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i += 5) {
        time_ms += 5;
        if (time_ms % 100 == 0) {
            bb_set_time(&core, time_ms, 0);
            bb_tick(&core, time_ms);
        }
        lv_timer_handler();
    }
}

static void tap(int x, int y)
{
    finger.x = x;
    finger.y = y;
    pressed = true;
    wait(80);
    pressed = false;
    wait(250);
}

static void drag(int x1, int y1, int x2, int y2, bool release, uint32_t hold_ms)
{
    finger.x = x1;
    finger.y = y1;
    pressed = true;
    wait(hold_ms);
    for (int i = 1; i <= 20; i++) {
        finger.x = x1 + (x2 - x1) * i / 20;
        finger.y = y1 + (y2 - y1) * i / 20;
        wait(30);
    }
    if (release) {
        pressed = false;
        wait(250);
    }
}

static void shot(const char *name)
{
    lv_refr_now(NULL);
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", outdir, name);
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        exit(1);
    }
    fprintf(f, "P6\n%d %d\n255\n", B, H);
    for (int i = 0; i < B * H; i++) {
        uint16_t c = frame[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 0x1F) * 255 / 31),
                                (unsigned char)(((c >> 5) & 0x3F) * 255 / 63),
                                (unsigned char)((c & 0x1F) * 255 / 31)};
        if (brightness == 0) rgb[0] = rgb[1] = rgb[2] = 0;
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("image %s\n", name);
}

/* platform mock */
static void p_brightness(uint8_t p) { brightness = p; }
static void p_clock(char *b, int n) { snprintf(b, (size_t)n, "21:47"); }
static void p_wifi(char *s, int ns, char *ip, int nip, int *rssi)
{
    snprintf(s, (size_t)ns, "Home");
    snprintf(ip, (size_t)nip, "192.168.1.57");
    *rssi = -58;
}
static const char *p_version(void) { return "1.0.0"; }
static const char *p_ap(void) { return "BootBox-2BC8"; }
static int p_scan(bb_ui_network_t *l, int max)
{
    const char *n[] = {"Home", "FRITZ!Box 7590 XY", "Guest"};
    int k = 0;
    for (; k < 3 && k < max; k++) {
        snprintf(l[k].ssid, sizeof l[k].ssid, "%s", n[k]);
        l[k].rssi = (int8_t)(-50 - 10 * k);
    }
    return k;
}
static void k_wake(void *c, int pc) { (void)c; (void)pc; wakes++; }
static void k_changed(void *c) { (void)c; bb_ui_update(); }

static void fresh_start(void)
{
    bb_settings_t st;
    bb_default_settings(&st);
    bb_hooks_t h = {0};
    h.wake = k_wake;
    h.changed = k_changed;
    bb_core_init(&core, &st, &h, time_ms);
    bb_pc_defaults(&core.pc[0], "Gaming-PC", true); /* three systems as in the 0.x firmware */
    bb_pc_runtime_init(&core, 0);
}

enum { W = 0, O = 1, BZ = 2 };

/* centre of tile i */
static int tile_y(int i) { return 34 + i * 84 + 38; }
static int card_y(int i) { return 32 + i * 70 + 32; } /* card i of the queue (not scrolled) */
#define EDGE_X(i) (8 + (i) * 54 + 24)

int main(int argc, char **argv)
{
    if (argc > 1) outdir = argv[1];
    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(B, H);
    lv_display_set_buffers(d, buffer, NULL, sizeof buffer, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(d, flush_cb);
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, finger_cb);
    lv_indev_set_long_press_time(in, 450);

    fresh_start();
    bb_ui_platform_t p = {0};
    p.brightness = p_brightness;
    p.clock = p_clock;
    p.wifi_info = p_wifi;
    p.version = p_version;
    p.ap_name = p_ap;
    p.wifi_scan = p_scan;
    bb_ui_start(&core, &p);
    bb_splash_skip(); /* the screenshots show the UI, not the start-up animation */
    wait(200);

    /* 1: PC off, everything empty */
    bb_pc_seen(&core, 0, false);
    wait(100);
    shot("01-home-pc-off");

    /* 2: queue empty, opened through the footer */
    tap(60, 302);
    wait(300);
    shot("02-queue-empty");

    /* 3: "+ Position 1" opens the choice */
    tap(80, card_y(0));
    wait(200);
    shot("03-position-1-choose");
    tap(80, 27 + 36 + 1 * 66 + 30); /* Omarchy */
    wait(300);
    shot("03b-position-1-omarchy");
    tap(80, card_y(1)); /* + position 2 */
    wait(200);
    tap(80, 27 + 36 + 2 * 66 + 30); /* Bazzite */
    wait(300);
    tap(20, 12); /* back */
    wait(300);
    shot("03c-home-with-queue");

    /* 4: tap on Windows while the PC is off: countdown, the queue stays */
    tap(80, tile_y(0));
    wait(1000);
    shot("04-countdown"); /* 2 s countdown: ring half gone, no number */

    /* 5: countdown over, the box wakes the PC */
    wait(3500);
    shot("05-waking");

    /* 6: GRUB fetches */
    char cfg[256];
    bb_boot_cfg(&core, 0, cfg, sizeof cfg);
    wait(400);
    shot("06-grub-fetched");
    printf("boot.cfg:\n%s", cfg);

    /* 7: GRUB reports the start */
    bb_booted(&core, 0, W);
    bb_pc_seen(&core, 0, true);
    wait(400);
    shot("07-started");
    wait(4500);

    /* 8: home page, Windows running, Omarchy next */
    shot("08-home-running");

    /* 9: tap on Bazzite while the PC runs: position 1 */
    tap(80, tile_y(2));
    wait(300);
    shot("09-queued");
    wait(3000);

    /* 10: queue with three entries */
    tap(60, 302);
    wait(300);
    shot("10-queue");
    /* hold row 3 and drag it up */
    drag(90, card_y(2), 90, 50, true, 600);
    wait(300);
    shot("11-queue-reordered");
    /* swipe row 2 to the right: half way (shot), then further and release */
    drag(60, card_y(1), 110, card_y(1), false, 60);
    shot("11b-swipe");
    drag(110, card_y(1), 170, card_y(1), true, 0);
    wait(400);
    shot("11c-deleted");
    /* a short swipe springs back */
    drag(60, card_y(0), 90, card_y(0), true, 60);
    wait(400);
    printf("queue: %d entries\n", core.pc[0].queue_n);

    /* long queue: scrolls */
    bb_os_t long_queue[6] = {O, BZ, W, O, BZ, W};
    bb_os_t before[BB_QUEUE_MAX];
    int n_before = core.pc[0].queue_n;
    memcpy(before, core.pc[0].queue, sizeof before);
    bb_queue_set(&core, 0, long_queue, 6);
    wait(300);
    shot("11d-long");
    drag(80, 280, 80, 60, true, 0);
    wait(800);
    shot("11e-long-scrolled");
    /* hold position 6 and drag it to the top edge: scrolls along */
    drag(80, 200, 80, 40, false, 600); /* position 6 (Windows) */
    wait(1500);
    pressed = false;
    wait(300);
    printf("after reordering with scrolling: %s first\n", bb_os_name(&core, 0, core.pc[0].queue[0]));
    bb_queue_set(&core, 0, before, n_before);
    wait(300);

    /* 12: settings */
    tap(20, 12);
    wait(300);
    tap(152, 12);
    wait(300);
    shot("12-settings");

    /* 15: Wi-Fi setup and keyboard */
    bb_ui_show_setup();
    wait(300);
    shot("15-wifi-setup");
    tap(86, 296);
    wait(300);
    shot("16-keyboard");

    /* 17: PC off: the box does not wake it on its own, the queue waits */
    bb_ui_page(BB_UI_PAGE_HOME);
    bb_pc_seen(&core, 0, false);
    wait(70000);
    shot("19-screensaver"); /* dimmed to 10 % on the device */
    wait(15000);
    shot("19b-screen-dark"); /* 20 s after the screensaver the backlight is off */
    printf("screen dark: %d, brightness %d\n", bb_ui_screen_dark(), brightness);
    tap(86, 160); /* tap on the screensaver: home page, no system starts */
    wait(300);
    shot("17-off-queue-waits");
    /* someone wakes the PC from elsewhere: GRUB gets position 1 */
    bb_boot_cfg(&core, 0, cfg, sizeof cfg);
    printf("boot.cfg after waking from elsewhere:\n%s", cfg);
    bb_booted(&core, 0, core.pc[0].fetched);
    bb_pc_seen(&core, 0, true);
    wait(300);
    shot("17b-position-1-started");

    /* 18: no answer after waking */
    bb_pc_seen(&core, 0, false);
    bb_choose(&core, 0, O, true);
    wait(BB_WAKE_TIMEOUT_MS + 500);
    shot("18-no-answer");

    /* ---------------------------------------------------------------- 1.0: free system tables */
    bb_pc_seen(&core, 0, true);
    bb_cancel(&core, 0);
    wait(31000);
    bb_ui_page(BB_UI_PAGE_HOME);
    tap(86, 160);
    {
        /* 4 systems, one without a logo (letter tile) */
        bb_system_t s4[4] = {*bb_template_find("windows"), *bb_template_find("omarchy"), *bb_template_find("bazzite"),
                             *bb_template_find("steamos")};
        bb_set_systems(&core, 0, s4, 4, 0);
        core.pc[0].running = 1;
        wait(300);
        shot("20-four-systems");
        /* 6 systems as a grid */
        bb_system_t s6[6] = {*bb_template_find("windows"), *bb_template_find("omarchy"), *bb_template_find("bazzite"),
                             *bb_template_find("steamos"), *bb_template_find("linux"), *bb_template_find("fedora")};
        strcpy(s6[4].name, "Mein Linux");
        s6[4].logo[0] = 0;
        s6[4].color = 0xD9C07E;
        bb_set_systems(&core, 0, s6, 6, 0);
        bb_queue_set(&core, 0, (bb_os_t[]){3}, 1);
        wait(300);
        shot("21-six-systems");
        tap(60, 302);
        wait(300);
        tap(80, card_y(1));
        wait(300);
        shot("22-six-choice");
        tap(20, 12);
        wait(200);
        tap(20, 12);
        wait(300);
        tap(152, 12);
        wait(300);
        shot("23-settings-six");

        /* ------------------------------------------------------------ 1.0: several PCs */
        bb_ui_page(BB_UI_PAGE_HOME);
        int pc2 = bb_pc_add(&core, "Werkbank");
        bb_system_t s2[2] = {*bb_template_find("debian"), *bb_template_find("windows")};
        bb_set_systems(&core, pc2, s2, 2, 0);
        bb_pc_seen(&core, pc2, false);
        wait(300);
        bb_ui_page(BB_UI_PAGE_PCS);
        wait(300);
        shot("24-pcs");
        tap(80, 34 + 72 + 32); /* second PC */
        wait(300);
        shot("25-pc-workbench");
        tap(80, tile_y(0)); /* Debian: countdown for the second PC */
        wait(1500);
        shot("26-countdown-workbench");
        tap(86, 296); /* Cancel */
        wait(300);
        tap(40, 12); /* header: back to the PC list */
        wait(300);
        shot("27-pcs-back");

        /* ------------------------------------------------------------ screensaver and test PC */
        wait(61000);
        shot("33-screensaver-two-pcs");
        tap(86, 160); /* goes straight to the home page of the first PC, not the PC list */
        wait(300);
        shot("34-after-screensaver");
        printf("after the screensaver: PC %d, wakes %d\n", bb_ui_active_pc(), wakes);
        bb_pc_hide(&core, pc2, true);
        wait(300);
        shot("35-test-pc-hidden");
        int wakes_before = wakes;
        bb_choose(&core, pc2, 0, false); /* test run on the hidden PC */
        wait(1000);
        shot("36-test-pc-starts-hidden");
        wait(3000);
        printf("test PC woken: %d, display shows PC %d\n", wakes - wakes_before, bb_ui_active_pc());
        bb_cancel(&core, pc2);
        wait(300);

        /* ------------------------------------------------------------ English */
        bb_settings_t en = core.settings;
        en.language = BB_LANG_EN;
        bb_set_settings(&core, &en);
        bb_ui_language_changed();
        bb_pc_remove(&core, pc2);
        bb_ui_pc(0);
        bb_ui_page(BB_UI_PAGE_HOME);
        bb_set_systems(&core, 0, s6, 3, 0);
        wait(300);
        shot("28-en-home");
        tap(60, 302);
        wait(300);
        shot("29-en-queue");
        tap(20, 12);
        wait(300);
        tap(152, 12);
        wait(300);
        shot("30-en-settings");

        /* the same countdown as in 4, in English */
        tap(20, 12);
        wait(300);
        bb_pc_seen(&core, 0, false);
        wait(300);
        tap(80, tile_y(0));
        wait(1000);
        shot("31-en-countdown");
        tap(86, 296); /* Cancel */
        wait(300);

        /* the PC list as in 24, in English */
        bb_pc_seen(&core, 0, true);
        core.pc[0].running = W;
        int pc3 = bb_pc_add(&core, "Workbench");
        bb_set_systems(&core, pc3, s2, 2, 0);
        bb_pc_seen(&core, pc3, false);
        wait(300);
        bb_ui_page(BB_UI_PAGE_PCS);
        wait(300);
        shot("32-en-pcs");

        /* the screensaver as in 19, in English: one PC, off */
        bb_pc_remove(&core, pc3);
        bb_ui_page(BB_UI_PAGE_HOME);
        bb_pc_seen(&core, 0, false);
        wait(70000);
        shot("37-en-screensaver");

        /* the queue as in 10, in English: Windows running, Bazzite, Omarchy, Bazzite queued */
        tap(86, 160); /* wake the screensaver: home page */
        wait(300);
        bb_pc_seen(&core, 0, true);
        core.pc[0].running = W;
        bb_queue_set(&core, 0, (bb_os_t[]){BZ, O, BZ}, 3);
        wait(300);
        tap(60, 302);
        wait(300);
        shot("38-en-queue");
    }

    printf("wakes: %d\n", wakes);
    return 0;
}
