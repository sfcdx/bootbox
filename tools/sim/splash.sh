#!/bin/sh
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds only the splash harness (LVGL + bb_splash.c + brand image, nothing of the UI or the core) and renders the
# start-up animation frame by frame into build/sim/splash/ (png/, contact.png, frames.txt), then checks the life
# cycle. Runs in the tools image; tools/sim/build.sh calls it first.
set -eu
cd "$(dirname "$0")/../.."
sh tools/fetch-lvgl.sh build/lvgl
[ -f firmware/generated/logos/bb_brand_96.c ] || sh tools/generate.sh
cmake -S tools/sim -B build/sim-splash -DLVGL_DIR="$(pwd)/build/lvgl" -DBB_SPLASH_ONLY=ON -DCMAKE_BUILD_TYPE=Debug > /dev/null
cmake --build build/sim-splash --target bootbox_splash -j"$(nproc)" 2>&1 | grep -E "warning|error" | grep -v "build/lvgl" || true
cmake --build build/sim-splash --target bootbox_splash -j"$(nproc)" > /dev/null
rm -rf build/sim/splash && mkdir -p build/sim/splash
./build/sim-splash/bootbox_splash build/sim/splash 20
python3 tools/sim/splash_sheet.py build/sim/splash
chown -R "$(stat -c %u:%g .)" build 2>/dev/null || true
