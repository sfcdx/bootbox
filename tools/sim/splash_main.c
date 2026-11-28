/*
 * Splash simulator without a window: plays bb_splash over a stand-in home page, steps LVGL time in fixed steps and
 * saves one PPM per step (frame_<ms>.ppm plus frames.txt with the animation time of each), then checks the life
 * cycle: done() exactly once, object gone, skip and tap end it early.
 * Only LVGL, bb_splash.c and the generated brand image are compiled in, nothing of the UI or the core.
 * Usage: bootbox_splash <output folder> [step ms, default 20]
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bb_splash.h"
#include "lvgl.h"

#define W 172
#define H 320

static uint16_t frame[W * H];
static uint16_t buf[W * H];
static uint32_t now_ms = 0;
static lv_point_t finger = {W / 2, H / 2};
static bool pressed = false;
static int done_calls = 0;
static uint32_t done_at = 0;
static int failures = 0;

static uint32_t tick_cb(void) { return now_ms; }

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *q = (const uint16_t *)px;
    int w = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2; y++) memcpy(&frame[y * W + a->x1], &q[(y - a->y1) * w], (size_t)w * 2);
    lv_display_flush_ready(d);
}

static void finger_cb(lv_indev_t *in, lv_indev_data_t *data)
{
    (void)in;
    data->point = finger;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void step(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i += 5) {
        now_ms += 5;
        lv_timer_handler();
    }
}

static void save(const char *dir, const char *name)
{
    lv_refr_now(NULL);
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        exit(1);
    }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        uint16_t c = frame[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 0x1F) * 255 / 31),
                                (unsigned char)(((c >> 5) & 0x3F) * 255 / 63), (unsigned char)((c & 0x1F) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void done_cb(void *ctx)
{
    done_calls++;
    done_at = now_ms - *(uint32_t *)ctx;
}

static void check(bool ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

/* stand-in for the home page that is already built below the splash */
static void home_page(void)
{
    lv_obj_t *s = lv_screen_active();
    lv_obj_set_style_bg_color(s, lv_color_hex(0x101418), 0);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *t = lv_obj_create(s);
        lv_obj_set_size(t, 150, 56);
        lv_obj_set_pos(t, 11, 40 + i * 66);
        lv_obj_set_style_bg_color(t, lv_color_hex(i == 0 ? 0xD9C07E : 0x2a2f36), 0);
        lv_obj_set_style_border_width(t, 0, 0);
        lv_obj_set_style_radius(t, 10, 0);
    }
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    uint32_t every = argc > 2 ? (uint32_t)atoi(argv[2]) : 20;
    if (every < 5) every = 5;

    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_buffers(d, buf, NULL, sizeof buf, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(d, flush_cb);
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, finger_cb);
    home_page();
    step(100);

    /* 1. full run, one frame per step */
    char list[512];
    snprintf(list, sizeof list, "%s/frames.txt", dir);
    FILE *fl = fopen(list, "w");
    if (!fl) {
        perror(list);
        return 1;
    }
    uint32_t total = bb_splash_duration_ms();
    uint32_t start = now_ms;
    bb_splash_play(lv_layer_top(), done_cb, &start);
    check(bb_splash_running(), "running after play");
    int n = 0;
    for (uint32_t target = 0; bb_splash_running(); target += every) {
        while (bb_splash_running() && bb_splash_elapsed_ms() < target && now_ms - start < total + 1000) step(5);
        if (!bb_splash_running()) break;
        uint32_t t = bb_splash_elapsed_ms();
        char name[64];
        snprintf(name, sizeof name, "frame_%04u", (unsigned)t);
        save(dir, name);
        fprintf(fl, "%d %u %s.ppm\n", n++, (unsigned)t, name);
        if (now_ms - start > total + 1000) break;
    }
    step(40);
    save(dir, "after");
    fprintf(fl, "%d after after.ppm\n", n);
    fclose(fl);
    printf("%d frames, duration %u ms, done after %u ms\n", n, (unsigned)total, (unsigned)done_at);
    check(done_calls == 1, "done called once");
    check(!bb_splash_running(), "not running at the end");
    check(lv_obj_get_child_count(lv_layer_top()) == 0, "splash object deleted");
    check(done_at >= total && done_at <= total + 60, "done at the end of the duration");
    step(500);
    check(done_calls == 1, "done not called again later");

    /* 2. skip in the middle */
    done_calls = 0;
    start = now_ms;
    bb_splash_play(lv_layer_top(), done_cb, &start);
    step(1500);
    save(dir, "skip_before");
    bb_splash_skip();
    check(done_calls == 1, "skip: done called at once");
    check(!bb_splash_running() && lv_obj_get_child_count(lv_layer_top()) == 0, "skip: object gone");
    bb_splash_skip();
    step(total + 200);
    check(done_calls == 1, "skip: no second done");
    save(dir, "skip_after");

    /* 3. a tap ends it too */
    done_calls = 0;
    start = now_ms;
    bb_splash_play(lv_layer_top(), done_cb, &start);
    step(600);
    pressed = true;
    step(60);
    pressed = false;
    step(60);
    check(done_calls == 1 && !bb_splash_running(), "tap: splash ended");
    check(lv_obj_get_child_count(lv_layer_top()) == 0, "tap: object gone");

    /* 4. play while playing: the first one ends (its done), the second runs to the end */
    done_calls = 0;
    start = now_ms;
    bb_splash_play(lv_layer_top(), done_cb, &start);
    step(300);
    bb_splash_play(lv_layer_top(), done_cb, &start);
    check(done_calls == 1 && bb_splash_running(), "replay: first ended, second running");
    check(lv_obj_get_child_count(lv_layer_top()) == 1, "replay: one splash object");
    step(total + 200);
    check(done_calls == 2 && !bb_splash_running(), "replay: second ended");

    printf("%s\n", failures ? "SPLASH CHECKS FAILED" : "all splash checks passed");
    return failures ? 1 : 0;
}
