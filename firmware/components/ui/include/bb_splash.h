/*
 * Start-up animation of the BootBox logo (splash), played once after power-on.
 * Same code in the firmware and the simulator. Call only with the LVGL lock held.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*bb_splash_done_t)(void *ctx);

/* Covers parent (normally lv_layer_top()) with a full-screen object, plays the animation, holds the final logo
   briefly, then deletes its object and calls done(ctx) (done may be NULL). */
void bb_splash_play(lv_obj_t *parent, bb_splash_done_t done, void *ctx);
/* Ends a running splash at once (as if it had finished); does nothing if none is running. */
void bb_splash_skip(void);
/* true while the splash is showing */
bool bb_splash_running(void);
/* Total length in milliseconds, including the hold at the end */
uint32_t bb_splash_duration_ms(void);
/* Position in the animation in milliseconds while running, else 0 (for tests and the simulator) */
uint32_t bb_splash_elapsed_ms(void);

#ifdef __cplusplus
}
#endif
