#!/bin/sh
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Generates the LVGL fonts of the BootBox from Work Sans (SIL OFL) and the LVGL symbols.
# Runs in the tools image (tools/Dockerfile), normally through tools/generate.sh.
# Output (generated, not in Git): firmware/generated/fonts/*.c
set -eu
cd "$(dirname "$0")/.."
SRC=assets/fonts/worksans.woff2
OUT=firmware/generated/fonts
B=build/fonts
mkdir -p "$B" "$OUT"
sh tools/fetch-lvgl.sh build/lvgl
SYM=build/lvgl/scripts/built_in_font/FontAwesome5-Solid+Brands+Regular.woff

python3 - "$SRC" "$B" <<'PY'
import sys
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
src, dest = sys.argv[1], sys.argv[2]
for name, weight in (("regular", 400), ("semibold", 600)):
    f = TTFont(src)
    if "fvar" in f:
        f = instancer.instantiateVariableFont(f, {"wght": weight})
    f.flavor = None
    f.save(f"{dest}/worksans-{name}.ttf")
    print("font", name, weight)
PY

TEXT="0x20-0x7E,0xA0-0xFF,0x20AC,0x2026,0x2013"
SYMBOLS="0xF053,0xF013,0xF00C,0xF00D,0xF0C9,0xF1EB,0xF00B,0xF11C,0xF55A,0xF078,0xF077,0xF8A2,0xF067,0xF011,0xF021"
make_font() { # name size style range with_symbols
  if [ "$5" = yes ]; then
    lv_font_conv --no-compress --format lvgl --bpp 4 --size "$2" --font "$B/worksans-$3.ttf" -r "$4" \
      --font "$SYM" -r "$SYMBOLS" --lv-include lvgl.h -o "$OUT/$1.c"
  else
    lv_font_conv --no-compress --format lvgl --bpp 4 --size "$2" --font "$B/worksans-$3.ttf" -r "$4" \
      --lv-include lvgl.h -o "$OUT/$1.c"
  fi
  echo "$1: $(wc -c < "$OUT/$1.c") bytes of source"
}
make_font bb_font_12 12 regular "$TEXT" yes
make_font bb_font_14 14 regular "$TEXT" yes
make_font bb_font_16b 16 semibold "$TEXT" yes
make_font bb_font_18b 18 semibold "$TEXT" no
make_font bb_font_22b 22 semibold "$TEXT" no
make_font bb_font_44b 44 semibold "0x20,0x30-0x39" no

# Files created in the container belong to root: hand them back to the owner of the working tree
chown -R "$(stat -c %u:%g .)" build firmware/generated 2>/dev/null || true
