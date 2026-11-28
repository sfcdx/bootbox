#!/bin/bash
# Release package from a firmware build (dist/): the single parts, one merged factory image for esptool and the
# web flasher page with its manifest for ESP Web Tools.
#
#   bash tools/release-package.sh <version>          (in the espressif/idf image, needs esptool)
#
# Result: release/ (files for the release) and release/flasher/ (static page for GitHub Pages), for both variants:
# bootbox-<v>-factory.bin and -ota.bin (Waveshare with display, flasher folder firmware/),
# bootbox-<v>-headless-factory.bin and -headless-ota.bin (without display, flasher folder firmware/headless/).
# Build both first: bash tools/build-firmware.sh all (or bash tools/build.sh release <version>).
# The flasher writes the parts one by one to their addresses; the NVS partition is left alone, so flashing again
# keeps the settings. Only "Erase device" in the flasher resets everything.
#
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Trap5
set -euo pipefail
cd "$(dirname "$0")/.."
V="${1:?version missing, e.g. 1.0.0}"
R=release
# variant | output of tools/build-firmware.sh | file name suffix | flasher folder | name in the manifest
VARIANTS=(
  "standard|dist||firmware|BootBox"
  "headless|dist/headless|-headless|firmware/headless|BootBox headless"
)
for v in "${VARIANTS[@]}"; do
  IFS='|' read -r name a _ _ _ <<< "$v"
  test -f "$a/bootbox.bin" || { echo "build first: bash tools/build-firmware.sh $name (or all)"; exit 1; }
done
rm -rf "$R"
mkdir -p "$R/flasher"
ESPTOOL="esptool.py"
command -v esptool.py > /dev/null || ESPTOOL="python3 -m esptool"
for v in "${VARIANTS[@]}"; do
  IFS='|' read -r name A suffix F title <<< "$v"
  mkdir -p "$R/flasher/$F"
  $ESPTOOL --chip esp32c6 merge_bin -o "$R/bootbox-$V$suffix-factory.bin" --flash_mode dio --flash_freq 80m --flash_size 8MB \
    0x0 "$A/bootloader.bin" 0x8000 "$A/partition-table.bin" 0xf000 "$A/ota_data_initial.bin" 0x20000 "$A/bootbox.bin"
  cp "$A/bootbox.bin" "$R/bootbox-$V$suffix-ota.bin"
  for t in bootloader partition-table ota_data_initial bootbox; do cp "$A/$t.bin" "$R/flasher/$F/$t.bin"; done
  cat > "$R/flasher/$F/manifest.json" <<EOT
{
  "name": "$title",
  "version": "$V",
  "new_install_prompt_erase": true,
  "builds": [
    {
      "chipFamily": "ESP32-C6",
      "parts": [
        { "path": "bootloader.bin", "offset": 0 },
        { "path": "partition-table.bin", "offset": 32768 },
        { "path": "ota_data_initial.bin", "offset": 61440 },
        { "path": "bootbox.bin", "offset": 131072 }
      ]
    }
  ]
}
EOT
done
sed "s/@VERSION@/$V/g" web/flasher/index.html > "$R/flasher/index.html"
cp assets/fonts/worksans.woff2 "$R/flasher/"
( cd "$R" && sha256sum bootbox-*.bin > SHA256SUMS && cd flasher && sha256sum firmware/*.bin firmware/headless/*.bin >> ../SHA256SUMS )
ls -la "$R" "$R/flasher/firmware" "$R/flasher/firmware/headless"
chown -R "$(stat -c %u:%g .)" "$R" 2> /dev/null || true
