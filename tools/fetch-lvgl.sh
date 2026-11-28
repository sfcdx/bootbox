#!/bin/sh
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Fetches LVGL in the version the firmware uses (firmware/main/idf_component.yml) into build/lvgl.
set -eu
VERSION=v9.5.0
DEST="${1:-build/lvgl}"
if [ -f "$DEST/lvgl.h" ] && grep -q "$VERSION" "$DEST/.bb-version" 2>/dev/null; then exit 0; fi
rm -rf "$DEST"
git -c advice.detachedHead=false clone -q --depth 1 -b "$VERSION" https://github.com/lvgl/lvgl.git "$DEST"
echo "$VERSION" > "$DEST/.bb-version"
