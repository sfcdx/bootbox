/* SPDX-FileCopyrightText: 2026 Trap5
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* LVGL configuration for the simulator. Values not listed: LVGL defaults. */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16
#define LV_USE_OS LV_OS_NONE
#define LV_MEM_SIZE (192 * 1024U)
#define LV_DEF_REFR_PERIOD 20
#define LV_DPI_DEF 160

#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1
#define LV_USE_ASSERT_OBJ 1

#define LV_FONT_MONTSERRAT_14 1
#define LV_USE_QRCODE 1
#define LV_USE_SNAPSHOT 0
#define LV_BUILD_EXAMPLES 0
#define LV_BUILD_DEMOS 0
#define LV_USE_THEME_DEFAULT 1

#endif
