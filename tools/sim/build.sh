#!/bin/sh
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the simulator and renders all screenshots into build/sim/images/ (with an overview index.html); the ones
# the documentation shows are copied to docs/images/. The splash frames go to build/sim/splash/ (tools/sim/splash.sh). Runs in the tools image (tools/build.sh sim).
set -eu
cd "$(dirname "$0")/../.."
sh tools/fetch-lvgl.sh build/lvgl
[ -f firmware/generated/fonts/bb_font_14.c ] || sh tools/generate.sh
sh tools/sim/splash.sh  # start-up animation first: it does not need the UI or the core
cmake -S tools/sim -B build/sim -DLVGL_DIR="$(pwd)/build/lvgl" -DCMAKE_BUILD_TYPE=Debug > /dev/null
cmake --build build/sim -j"$(nproc)" 2>&1 | grep -E "warning|error" | grep -v "build/lvgl" || true
cmake --build build/sim -j"$(nproc)" > /dev/null
rm -rf build/sim/ppm && mkdir -p build/sim/ppm
./build/sim/bootbox_sim build/sim/ppm
rm -rf build/sim/images
python3 tools/sim/images.py build/sim/ppm build/sim/images docs/images

chown -R "$(stat -c %u:%g .)" build docs/images 2>/dev/null || true
