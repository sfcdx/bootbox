#!/bin/sh
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Generates everything the firmware and the simulator need but Git does not keep: the LVGL fonts and the logos
# as C arrays and the web PNGs, all in firmware/generated/. Runs in the tools image:
#   docker build -t bootbox-tools tools
#   docker run --rm -v "$PWD:/w" -w /w bootbox-tools sh tools/generate.sh
# tools/build.sh does both for you.
set -eu
cd "$(dirname "$0")/.."
rm -rf firmware/generated
sh tools/gen-fonts.sh
sh tools/gen-logos.sh
echo "firmware/generated: $(find firmware/generated -type f | wc -l) files"
