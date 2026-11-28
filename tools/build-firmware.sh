#!/bin/bash
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the firmware in the espressif/idf image (tools/build.sh calls it for you):
#   docker run --rm -v "$PWD:/w" -w /w espressif/idf:v5.5.6 bash tools/build-firmware.sh [variant]
# Needs firmware/generated/ first (tools/generate.sh in the tools image).
#
# VARIANT (environment or first argument):
#   standard  Waveshare ESP32-C6-Touch-LCD-1.47 with display (default), result in dist/
#   headless  without a display, e.g. ESP32-C6-DevKitC-1-N8 (sdkconfig.defaults without CONFIG_LV_*, plus
#             sdkconfig.headless), result in dist/headless/
#   all       both, one after the other
# Result per variant: bootloader.bin, partition-table.bin, ota_data_initial.bin, bootbox.bin, flash_args
set -eo pipefail
VARIANT="${1:-${VARIANT:-standard}}"
if [ "$VARIANT" = all ]; then
  bash "$0" standard
  exec bash "$0" headless
fi
cd "$(dirname "$0")/../firmware"
test -f generated/web_logos.c || { echo "firmware/generated/ is missing: run tools/generate.sh first (or tools/build.sh)"; exit 1; }
. "$IDF_PATH/export.sh" > /dev/null
OWNER="$(stat -c %u:%g ..)"
trap 'chown -R "$OWNER" . ../dist 2> /dev/null || true' EXIT
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0='*'
case "$VARIANT" in
  standard)
    B=build
    CFG="$PWD/sdkconfig"
    DEFAULTS="$PWD/sdkconfig.defaults"
    OUT=../dist
    ;;
  headless)
    B=build-headless
    CFG="$PWD/build-headless/sdkconfig"
    # sdkconfig.defaults without the LVGL lines (LVGL is not in this build, otherwise one Kconfig warning per line).
    # Not inside the build folder: set-target does not clean a folder without CMakeCache.txt.
    grep -v '^CONFIG_LV_' sdkconfig.defaults > sdkconfig.headless.base.new
    if cmp -s sdkconfig.headless.base.new sdkconfig.headless.base; then
      rm sdkconfig.headless.base.new
    else
      mv sdkconfig.headless.base.new sdkconfig.headless.base
    fi
    DEFAULTS="$PWD/sdkconfig.headless.base;$PWD/sdkconfig.headless"
    OUT=../dist/headless
    ;;
  *) echo "unknown variant: $VARIANT (standard, headless, all)"; exit 2 ;;
esac
IDF=(idf.py -B "$B" -D SDKCONFIG="$CFG" -D SDKCONFIG_DEFAULTS="$DEFAULTS" -D BOOTBOX_VARIANT="$VARIANT")
for d in ${DEFAULTS//;/ }; do [ "$CFG" -nt "$d" ] || rm -f "$CFG"; done
[ -f "$B/CMakeCache.txt" ] || "${IDF[@]}" set-target esp32c6 > /dev/null
rm -f "$B/bootbox.bin"
LOG="$B.log"
"${IDF[@]}" build > "$LOG" 2>&1 || true
echo "== variant $VARIANT"
grep -E "error|warning: |Project build complete|binary size" "$LOG" | grep -v "managed_components" || true
test -f "$B/bootbox.bin" || { grep -v "riscv32-esp-elf-gcc\|^ccache" "$LOG" | grep -A8 -m12 "error" | head -120; exit 1; }
mkdir -p "$OUT"
rm -f "$OUT"/*.bin "$OUT"/flash_args "$OUT"/dependencies.lock
cp "$B/bootloader/bootloader.bin" "$B/partition_table/partition-table.bin" "$B/ota_data_initial.bin" \
   "$B/bootbox.bin" "$B/flash_args" "$OUT/"
LOCK=dependencies.lock
[ "$VARIANT" = standard ] || LOCK="dependencies.$VARIANT.lock"
cp "$LOCK" "$OUT/dependencies.lock" 2>/dev/null || true
"${IDF[@]}" size 2> /dev/null | grep -E "Used stat|Total image|Flash Code|DIRAM" | head -8 || true
