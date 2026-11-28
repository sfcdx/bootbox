/*
 * Start-up animation of the BootBox logo (splash), played once after power-on.
 *
 * Follows the draft Sam approved (assets/brand/splash-entwurf.html) with every time multiplied by 1.2:
 *   1. the three tiles fade in grey from the bottom to the top (slight rise and growth from 85 %),
 *   2. the beige border draws itself like a snake, from the top centre clockwise, round caps at both ends,
 *   3. the top tile turns gold with a soft glow and a 15 % pulse,
 *   4. 35 % of the pulse time later the whole logo pulses 2.5 %, both pulses end together,
 *   5. the logo stays still, cross-fades in 200 ms to the screensaver image (bb_brand_96, centred) and stays.
 * One lv_anim drives a timeline in milliseconds; a draw callback paints the logo for that moment from plain shapes
 * (rounded rectangles, arcs, one box shadow), so only the logo area is redrawn and nothing is transformed as an
 * image. Geometry comes from assets/brand/bootbox.svg (viewBox 100 x 100), scaled to the 96 px screensaver logo.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include "bb_splash.h"

#include <math.h>
#include <stddef.h>

LV_IMAGE_DECLARE(bb_brand_96);

/* ---- timeline in ms (draft value x 1.2) ---- */
#define T_TILE3 180u   /* bottom tile fades in (draft 0.15 s) */
#define T_TILE2 504u   /* 0.42 s */
#define T_TILE1 828u   /* top tile, 0.69 s */
#define D_TILE 384u    /* 0.32 s each */
#define T_SNAKE 1176u  /* border, 0.98 s */
#define D_SNAKE 1260u  /* 1.05 s */
#define T_GOLD 2460u   /* gold, glow and tile pulse start together, 2.05 s */
#define D_GOLD 600u    /* 0.5 s */
#define D_PULSE 660u   /* tile pulse to 115 %, 0.55 s */
#define D_GLOW 1080u   /* 0.9 s */
#define T_ZOOM 2688u   /* logo pulse to 102.5 %, 2.24 s (35 % of the tile pulse after it) */
#define D_ZOOM 432u    /* 0.36 s, ends with the tile pulse at 3120 ms */
#define T_END 3540u    /* glow gone, from here on the logo is still */
#define D_FADE 200u    /* cross-fade to the screensaver image */
#define D_HOLD 400u    /* final logo before the splash goes, fade included */
#define T_TOTAL (T_END + D_HOLD)

/* ---- logo geometry in viewBox units (assets/brand/bootbox.svg) ---- */
#define LOGO_PX 96.0f            /* same size as the screensaver logo */
#define U (LOGO_PX / 100.0f)     /* pixels per unit */
#define BOX_X 23.0f              /* box (stroke centre line) */
#define BOX_Y 7.0f
#define BOX_W 54.0f
#define BOX_H 86.0f
#define BOX_R 13.0f
#define STROKE 6.0f
#define TILE_X 33.0f
#define TILE_W 34.0f
#define TILE_H 17.0f
#define TILE_R 5.0f
static const float TILE_Y[3] = {20.0f, 42.0f, 64.0f}; /* top, middle, bottom */
static const uint32_t TILE_T[3] = {T_TILE1, T_TILE2, T_TILE3};
#define GLOW_X 31.0f
#define GLOW_Y 18.0f
#define GLOW_W 38.0f
#define GLOW_H 21.0f
#define GLOW_R 7.0f
#define GLOW_BLUR 24 /* box shadow width in px, close to the draft's Gaussian blur (sigma 5 units) */
#define FILL_OPA 0.32f
#define GLOW_CORE 0.96f /* the blurred glow under the centre of the top tile (draft: Gaussian, sigma 5 units) */
/* Border path length in units: 4 straight parts (14 + 60 + 28 + 60 + 14) and 4 quarter circles of radius 13.
   The draft's dash is ceil(length) + 1 long, so the snake closes just before its animation ends. */
#define PATH_LEN (176.0f + 26.0f * 3.14159265f)
#define DASH_LEN 259.0f

#define COL_BG 0x000000
#define COL_BOX 0x121212
#define COL_BEIGE 0xF2EEE6
#define COL_GOLD 0xD9C07E

/* ---- easing (CSS cubic-bezier) ---- */
typedef struct {
    float x1, y1, x2, y2;
} bezier_t;

static const bezier_t EASE_TILE = {0.2f, 0.8f, 0.2f, 1.2f};    /* overshoots slightly */
static const bezier_t EASE_SNAKE = {0.55f, 0.05f, 0.35f, 1.0f};
static const bezier_t EASE_OUT = {0.0f, 0.0f, 0.58f, 1.0f};
static const bezier_t EASE_IN_OUT = {0.42f, 0.0f, 0.58f, 1.0f};

static float bez_coord(float t, float a, float b) /* one axis of the curve from (0,0) to (1,1) */
{
    float u = 1.0f - t;
    return 3.0f * u * u * t * a + 3.0f * u * t * t * b + t * t * t;
}

static float ease(const bezier_t *e, float x)
{
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    float lo = 0.0f, hi = 1.0f, t = x;
    for (int i = 0; i < 20; i++) { /* x(t) rises monotonically for all curves above */
        float xt = bez_coord(t, e->x1, e->x2);
        if (fabsf(xt - x) < 1e-4f) break;
        if (xt < x)
            lo = t;
        else
            hi = t;
        t = 0.5f * (lo + hi);
    }
    return bez_coord(t, e->y1, e->y2);
}

/* progress 0..1 of a phase that starts at start and lasts dur */
static float phase(uint32_t t, uint32_t start, uint32_t dur)
{
    if (t <= start) return 0.0f;
    if (t >= start + dur) return 1.0f;
    return (float)(t - start) / (float)dur;
}

/* keyframes 0 % = a, k = b, 100 % = a, each part eased on its own like CSS */
static float there_and_back(float p, float k, float a, float b, const bezier_t *e)
{
    if (p <= 0.0f || p >= 1.0f) return a;
    if (p < k) return a + (b - a) * ease(e, p / k);
    return b + (a - b) * ease(e, (p - k) / (1.0f - k));
}

/* ---- state ---- */
static struct {
    lv_obj_t *obj;
    bb_splash_done_t done;
    void *ctx;
    uint32_t t; /* timeline position in ms */
    bool running;
} S;

/* ---- drawing ---- */
typedef struct {
    float bx, by, k; /* pixel = b + unit * k (logo zoom included) */
} view_t;

static int32_t rnd(float v) { return (int32_t)lroundf(v); }

static lv_area_t area_of(const view_t *v, float x, float y, float w, float h)
{
    lv_area_t a;
    a.x1 = rnd(v->bx + x * v->k);
    a.y1 = rnd(v->by + y * v->k);
    a.x2 = rnd(v->bx + (x + w) * v->k) - 1;
    a.y2 = rnd(v->by + (y + h) * v->k) - 1;
    return a;
}

/* the whole pixels inside a rectangle: the border's outer edge stays within the opaque part of the screensaver
   image, so the cross-fade to it at the end shows no seam at the anti-aliased rim */
static lv_area_t area_inside(const view_t *v, float x, float y, float w, float h)
{
    lv_area_t a;
    a.x1 = (int32_t)ceilf(v->bx + x * v->k - 0.02f);
    a.y1 = (int32_t)ceilf(v->by + y * v->k - 0.02f);
    a.x2 = (int32_t)floorf(v->bx + (x + w) * v->k + 0.02f) - 1;
    a.y2 = (int32_t)floorf(v->by + (y + h) * v->k + 0.02f) - 1;
    return a;
}

static void fill(lv_layer_t *layer, const lv_area_t *a, int32_t radius, lv_color_t c, lv_opa_t opa)
{
    if (opa <= LV_OPA_MIN || a->x2 < a->x1 || a->y2 < a->y1) return;
    lv_draw_fill_dsc_t d;
    lv_draw_fill_dsc_init(&d);
    d.radius = radius;
    d.color = c;
    d.opa = opa;
    lv_draw_fill(layer, &d, a);
}

static void arc(lv_layer_t *layer, int32_t cx, int32_t cy, int32_t r, int32_t w, int32_t a0, int32_t a1, bool rounded)
{
    if (a1 <= a0) return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = lv_color_hex(COL_BEIGE);
    d.width = w;
    d.center.x = cx;
    d.center.y = cy;
    d.radius = (uint16_t)r;
    d.start_angle = a0;
    d.end_angle = a1;
    d.rounded = rounded;
    lv_draw_arc(layer, &d);
}

/* round end of the stroke, centred on (x, y) in pixels */
static void cap(lv_layer_t *layer, float x, float y, int32_t w)
{
    lv_area_t a;
    a.x1 = rnd(x - w / 2.0f);
    a.y1 = rnd(y - w / 2.0f);
    a.x2 = a.x1 + w - 1;
    a.y2 = a.y1 + w - 1;
    fill(layer, &a, LV_RADIUS_CIRCLE, lv_color_hex(COL_BEIGE), LV_OPA_COVER);
}

/* The border: outer rectangle o, corner radius r, stroke w. len = visible length in units from the top centre,
   clockwise; len >= PATH_LEN draws the closed border. */
static void border(lv_layer_t *layer, const view_t *v, float len)
{
    lv_area_t o = area_inside(v, BOX_X - STROKE / 2, BOX_Y - STROKE / 2, BOX_W + STROKE, BOX_H + STROKE);
    int32_t w = rnd(STROKE * v->k);
    int32_t r = rnd((BOX_R + STROKE / 2) * v->k);
    if (len >= PATH_LEN) {
        lv_draw_border_dsc_t d;
        lv_draw_border_dsc_init(&d);
        d.color = lv_color_hex(COL_BEIGE);
        d.width = w;
        d.radius = r;
        d.side = LV_BORDER_SIDE_FULL;
        lv_draw_border(layer, &d, &o);
        return;
    }
    if (len <= 0.0f) return;

    lv_color_t beige = lv_color_hex(COL_BEIGE);
    /* corner centres in pixel edges (same convention as lv_draw_arc), the stroke's centre line, the top centre */
    int32_t xl = o.x1 + r, xr = o.x2 + 1 - r, yt = o.y1 + r, yb = o.y2 + 1 - r;
    float cl = o.x1 + w / 2.0f, cr = o.x2 + 1 - w / 2.0f, ct = o.y1 + w / 2.0f, cb = o.y2 + 1 - w / 2.0f;
    float xm = v->bx + 50.0f * v->k;
    const float q = BOX_R * 3.14159265f / 2.0f; /* quarter circle */
    /* the nine parts of the path in drawing order: lengths in units */
    const float part[9] = {14.0f, q, 60.0f, q, 28.0f, q, 60.0f, q, 14.0f};

    cap(layer, xm, ct, w); /* tail */
    float done = 0.0f;
    for (int i = 0; i < 9 && done < len; i++) {
        float f = (len - done) / part[i];
        bool whole = f >= 1.0f;
        if (whole) f = 1.0f;
        done += part[i];
        lv_area_t a;
        float hx = 0, hy = 0; /* head of a partial straight part */
        switch (i) {
        case 0: /* top, centre to the right */
        case 8: /* top, left corner to the centre */
        {
            float x0 = i == 0 ? xm : (float)xl, x1 = i == 0 ? (float)xr : xm;
            hx = x0 + (x1 - x0) * f;
            hy = ct;
            a.x1 = rnd(x0);
            a.x2 = rnd(hx) - 1;
            a.y1 = o.y1;
            a.y2 = o.y1 + w - 1;
            break;
        }
        case 2: /* right side, down */
            hx = cr;
            hy = yt + (yb - yt) * f;
            a.x1 = o.x2 - w + 1;
            a.x2 = o.x2;
            a.y1 = yt;
            a.y2 = rnd(hy) - 1;
            break;
        case 4: /* bottom, to the left */
            hx = xr - (xr - xl) * f;
            hy = cb;
            a.x1 = rnd(hx);
            a.x2 = xr - 1;
            a.y1 = o.y2 - w + 1;
            a.y2 = o.y2;
            break;
        case 6: /* left side, up */
            hx = cl;
            hy = yb - (yb - yt) * f;
            a.x1 = o.x1;
            a.x2 = o.x1 + w - 1;
            a.y1 = rnd(hy);
            a.y2 = yb - 1;
            break;
        default: { /* corners: 1 top right, 3 bottom right, 5 bottom left, 7 top left; 0 deg = 3 o'clock */
            static const int16_t start[9] = {0, 270, 0, 0, 0, 90, 0, 180, 0};
            int32_t cx = (i == 1 || i == 3) ? xr : xl, cy = (i == 1 || i == 7) ? yt : yb;
            int32_t deg = whole ? 90 : LV_MAX(1, rnd(90.0f * f));
            arc(layer, cx, cy, r, w, start[i], start[i] + deg, !whole);
            continue;
        }
        }
        fill(layer, &a, 0, beige, LV_OPA_COVER);
        if (!whole) cap(layer, hx, hy, w);
    }
}

/* The glow: a box shadow of the glow rectangle. LVGL leaves the shadow out under the shadow's own object, but the
   draft's glow also lies under the (partly transparent) top tile, so the object is put 64 px higher and the shadow
   moved back down by the same offset. a = opacity. */
static void glow(lv_layer_t *layer, const view_t *v, float z, float a)
{
    lv_opa_t opa = (lv_opa_t)rnd(a * 255.0f);
    if (opa <= LV_OPA_MIN) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP;
    d.border_width = 0;
    d.shadow_color = lv_color_hex(COL_GOLD);
    d.shadow_opa = opa;
    d.shadow_width = rnd(GLOW_BLUR * z);
    d.shadow_offset_y = 64;
    d.radius = rnd(GLOW_R * v->k);
    lv_area_t ga = area_of(v, GLOW_X, GLOW_Y, GLOW_W, GLOW_H);
    ga.y1 -= 64;
    ga.y2 -= 64;
    lv_draw_rect(layer, &d, &ga);
}

/* the same, but only inside clip */
static void glow_clipped(lv_layer_t *layer, const view_t *v, float z, float a, const lv_area_t *clip)
{
    lv_area_t keep = layer->_clip_area;
    lv_area_t c = {LV_MAX(keep.x1, clip->x1), LV_MAX(keep.y1, clip->y1), LV_MIN(keep.x2, clip->x2),
                   LV_MIN(keep.y2, clip->y2)};
    if (c.x1 > c.x2 || c.y1 > c.y2) return;
    layer->_clip_area = c;
    glow(layer, v, z, a);
    layer->_clip_area = keep;
}

/* A fading-in tile as one opaque colour: the step between the box and the settled tile grey, chosen directly in
   RGB565 so the hue never drifts. Box and settled grey are taken as LVGL stores them (RGB888 truncated to 5/6/5
   bits, like the screensaver image); one shared step count drives all three channels, so red and green (6 bits,
   twice the steps) stay locked together and blue stays at or just below them, as in the settled grey. A plain RGB888 mix truncated per channel
   would wander through pink and green tints on the way. vis = tile opacity 0..1. */
static lv_color_t tile_on_box(float vis)
{
    lv_color_t box = lv_color_hex(COL_BOX);
    lv_color_t end = lv_color_mix(lv_color_hex(COL_BEIGE), box, (uint8_t)rnd(FILL_OPA * 255.0f));
    int32_t r0 = box.red >> 3, g0 = box.green >> 2, b0 = box.blue >> 3;
    int32_t r1 = end.red >> 3, g1 = end.green >> 2, b1 = end.blue >> 3;
    int32_t n = LV_MAX(LV_MAX(r1 - r0, b1 - b0), 1);           /* steps of the 5-bit channels */
    int32_t k = rnd(n * (vis < 0.0f ? 0.0f : vis > 1.0f ? 1.0f : vis)); /* this step */
    lv_color_t c;
    c.red = (uint8_t)((r0 + ((r1 - r0) * k + n / 2) / n) << 3); /* nearest 5/6-bit value on the line */
    c.green = (uint8_t)((g0 + ((g1 - g0) * k + n / 2) / n) << 2);
    c.blue = (uint8_t)((b0 + ((b1 - b0) * k + n / 2) / n) << 3);
    return c;
}

/* The top tile while it turns gold, as one opaque colour composed in RGB888: its fill (beige -> gold, opacity
   0.32 -> 1) over the glow core over the box. LVGL's RGB565 blending of a translucent fill would tint it. */
static lv_color_t top_tile(float gold, float glow)
{
    lv_color_t under = lv_color_mix(lv_color_hex(COL_GOLD), lv_color_hex(COL_BOX), (uint8_t)rnd(glow * 255.0f));
    lv_color_t col = lv_color_mix(lv_color_hex(COL_GOLD), lv_color_hex(COL_BEIGE), (uint8_t)rnd(gold * 255.0f));
    float opa = FILL_OPA + (1.0f - FILL_OPA) * gold;
    return lv_color_mix(col, under, (uint8_t)rnd(opa * 255.0f));
}

static void draw_cb(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(lv_event_get_target_obj(e), &c);
    float ox = c.x1 + lv_area_get_width(&c) / 2 - LOGO_PX / 2; /* top left of the logo, centred */
    float oy = c.y1 + lv_area_get_height(&c) / 2 - LOGO_PX / 2;
    uint32_t t = S.t > T_END ? T_END : S.t;
    lv_area_t ia = {(int32_t)ox, (int32_t)oy, (int32_t)ox + bb_brand_96.header.w - 1,
                    (int32_t)oy + bb_brand_96.header.h - 1};
    lv_draw_image_dsc_t img;
    lv_draw_image_dsc_init(&img);
    img.src = &bb_brand_96;
    img.opa = (lv_opa_t)rnd(255.0f * phase(S.t, T_END, D_FADE));
    if (img.opa >= LV_OPA_MAX) { /* end: only the screensaver image */
        lv_draw_image(layer, &img, &ia);
        return;
    }

    /* logo pulse around the centre (50, 50) */
    float z = there_and_back(phase(t, T_ZOOM, D_ZOOM), 0.45f, 1.0f, 1.025f, &EASE_IN_OUT);
    view_t v = {ox + 50.0f * U * (1.0f - z), oy + 50.0f * U * (1.0f - z), U * z};

    lv_area_t a = area_of(&v, BOX_X, BOX_Y, BOX_W, BOX_H);
    fill(layer, &a, rnd(BOX_R * v.k), lv_color_hex(COL_BOX), LV_OPA_COVER);

    /* tiles, bottom first like the SVG; the top tile is drawn after the glow once it turns gold */
    lv_area_t tile[3];
    for (int i = 2; i >= 0; i--) {
        float p = ease(&EASE_TILE, phase(t, TILE_T[i], D_TILE));
        float vis = p > 1.0f ? 1.0f : p;
        float scale = 0.85f + 0.15f * p, dy = 6.0f * (1.0f - p);
        if (i == 0 && t > T_GOLD) {
            scale = there_and_back(phase(t, T_GOLD, D_PULSE), 0.45f, 1.0f, 1.15f, &EASE_IN_OUT);
            dy = 0.0f;
        }
        float cx = TILE_X + TILE_W / 2, cy = TILE_Y[i] + TILE_H / 2 + dy;
        float hw = TILE_W / 2 * scale, hh = TILE_H / 2 * scale;
        tile[i] = area_of(&v, cx - hw, cy - hh, 2 * hw, 2 * hh);
        if (t <= TILE_T[i] || (i == 0 && t > T_GOLD)) continue;
        fill(layer, &tile[i], rnd(TILE_R * scale * v.k), tile_on_box(vis), LV_OPA_COVER);
    }

    if (t > T_GOLD) {
        /* glow: 0 -> 0.85 at 30 % -> 0, ease-out. Over the middle tile it shows through only 68 %, as in the draft
           where the glow lies below that tile; so: full strength above and beside that tile, 68 % on it. */
        float g = there_and_back(phase(t, T_GOLD, D_GLOW), 0.3f, 0.0f, 0.85f, &EASE_OUT);
        const lv_area_t *m = &tile[1];
        lv_area_t above = {c.x1, c.y1, c.x2, m->y1 - 1};
        lv_area_t left = {c.x1, m->y1, m->x1 - 1, c.y2};
        lv_area_t right = {m->x2 + 1, m->y1, c.x2, c.y2};
        lv_area_t on = {m->x1, m->y1, m->x2, c.y2};
        glow_clipped(layer, &v, z, g, &above);
        glow_clipped(layer, &v, z, g, &left);
        glow_clipped(layer, &v, z, g, &right);
        glow_clipped(layer, &v, z, g * (1.0f - FILL_OPA), &on);

        /* top tile: beige 32 % -> gold 100 %, ease-out, over the glow (opaque, mixed here) */
        float gold = ease(&EASE_OUT, phase(t, T_GOLD, D_GOLD));
        float scale = there_and_back(phase(t, T_GOLD, D_PULSE), 0.45f, 1.0f, 1.15f, &EASE_IN_OUT);
        fill(layer, &tile[0], rnd(TILE_R * scale * v.k), top_tile(gold, g * GLOW_CORE), LV_OPA_COVER);
    }

    /* border: visible length grows like the draft's dash offset */
    border(layer, &v, DASH_LEN * ease(&EASE_SNAKE, phase(t, T_SNAKE, D_SNAKE)));

    /* hold: fade over to the screensaver image so the last frame is exactly that logo (sub-pixel edges differ) */
    if (img.opa > LV_OPA_MIN) lv_draw_image(layer, &img, &ia);
}

/* ---- life cycle ---- */
static void anim_cb(void *var, int32_t v);

/* the part of the screen the logo can touch, pulse and glow included */
static void invalidate(void)
{
    lv_area_t c;
    lv_obj_get_coords(S.obj, &c);
    int32_t cx = c.x1 + lv_area_get_width(&c) / 2, cy = c.y1 + lv_area_get_height(&c) / 2;
    int32_t hw = (int32_t)(LOGO_PX * 0.36f) + GLOW_BLUR / 2 + 4, hh = (int32_t)(LOGO_PX * 0.5f) + 4;
    lv_area_t a = {cx - hw, cy - hh, cx + hw, cy + hh};
    lv_obj_invalidate_area(S.obj, &a);
}

static void finish(void)
{
    if (!S.running) return;
    lv_anim_delete(&S, anim_cb);
    lv_obj_t *obj = S.obj;
    bb_splash_done_t done = S.done;
    void *ctx = S.ctx;
    S.obj = NULL;
    S.done = NULL;
    S.running = false;
    if (obj) lv_obj_delete(obj);
    if (done) done(ctx);
}

static void anim_cb(void *var, int32_t v)
{
    (void)var;
    uint32_t before = S.t;
    S.t = (uint32_t)v;
    if (S.obj && before <= T_END + D_FADE) invalidate(); /* still after the fade */
}

static void anim_done_cb(lv_anim_t *a)
{
    (void)a;
    finish();
}

static void skip_async(void *p)
{
    (void)p;
    finish();
}

static void event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED) {
        lv_async_call(skip_async, NULL); /* a tap ends the splash; not while the object is busy with its event */
    }
    else if (code == LV_EVENT_DELETE && lv_event_get_target(e) == S.obj) {
        S.obj = NULL; /* deleted from outside (parent cleaned): end as if finished */
        finish();
    }
}

void bb_splash_play(lv_obj_t *parent, bb_splash_done_t done, void *ctx)
{
    if (S.running) finish();
    if (!parent) parent = lv_layer_top();
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, 0, 0);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(obj, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE); /* takes the touches meant for the page below */
    lv_obj_add_event_cb(obj, draw_cb, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(obj, event_cb, LV_EVENT_ALL, NULL);

    S.obj = obj;
    S.done = done;
    S.ctx = ctx;
    S.t = 0;
    S.running = true;

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &S);
    lv_anim_set_exec_cb(&a, anim_cb);
    lv_anim_set_values(&a, 0, (int32_t)T_TOTAL);
    lv_anim_set_duration(&a, T_TOTAL);
    lv_anim_set_path_cb(&a, lv_anim_path_linear); /* the timeline itself is linear, every phase has its easing */
    lv_anim_set_completed_cb(&a, anim_done_cb);
    lv_anim_start(&a);
}

void bb_splash_skip(void) { finish(); }

bool bb_splash_running(void) { return S.running; }

uint32_t bb_splash_duration_ms(void) { return T_TOTAL; }

uint32_t bb_splash_elapsed_ms(void) { return S.running ? S.t : 0; }
