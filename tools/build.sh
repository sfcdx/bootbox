#!/bin/bash
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds everything with Docker only, no local toolchain needed:
#   bash tools/build.sh firmware [standard|headless|all]   firmware into dist/ (default: standard)
#   bash tools/build.sh sim                                simulator screenshots into build/sim/images/
#   bash tools/build.sh grub                               BootBox GRUB (BOOTX64.EFI) into build/grub/
#   bash tools/build.sh release <version>                  both firmware variants, release files into release/
#   bash tools/build.sh generate                           only firmware/generated/ (fonts, logos)
set -euo pipefail
cd "$(dirname "$0")/.."
IDF_IMAGE=espressif/idf:v5.5.6
TOOLS_IMAGE=bootbox-tools:3
GRUB_IMAGE=bootbox-grub:3
run() { local img="$1"; shift; docker run --rm -v "$PWD:/w" -w /w "$img" "$@"; }
tools_image() { docker image inspect "$TOOLS_IMAGE" > /dev/null 2>&1 || docker build -t "$TOOLS_IMAGE" tools; }
generate() { tools_image; run "$TOOLS_IMAGE" sh tools/generate.sh; }
case "${1:-}" in
  firmware) generate; run "$IDF_IMAGE" bash tools/build-firmware.sh "${2:-standard}" ;;
  sim) generate; run "$TOOLS_IMAGE" sh tools/sim/build.sh ;;
  grub)
    docker image inspect "$GRUB_IMAGE" > /dev/null 2>&1 || docker build -t "$GRUB_IMAGE" grub/builder
    run "$GRUB_IMAGE" bash grub/builder/build.sh ;;
  release)
    generate
    run "$IDF_IMAGE" bash -c "bash tools/build-firmware.sh all && . \"\$IDF_PATH/export.sh\" > /dev/null && bash tools/release-package.sh ${2:?version missing, e.g. 1.0.0}" ;;
  generate) generate ;;
  *) sed -n '4,9p' "$0" | sed 's/^# //'; exit 2 ;;
esac
