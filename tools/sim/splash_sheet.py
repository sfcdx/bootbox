# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
"""Turns the splash frames (PPM from bootbox_splash) into PNGs and a contact sheet with the time of each frame.

    python3 tools/sim/splash_sheet.py build/sim/splash
Reads <dir>/frames.txt and <dir>/*.ppm, writes <dir>/png/*.png and <dir>/contact.png (logo area of every frame).
Then checks that the last frame shows exactly the screensaver logo (build/logos/bb_brand_96.png from
tools/gen-logos.sh, centred on black), up to RGB565 rounding.
"""
import pathlib
import sys

import numpy as np

from PIL import Image, ImageDraw

d = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "build/sim/splash")
png = d / "png"
png.mkdir(parents=True, exist_ok=True)
frames = []
for line in (d / "frames.txt").read_text().splitlines():
    idx, t, name = line.split()
    im = Image.open(d / name).convert("RGB")
    out = png / (pathlib.Path(name).stem + ".png")
    im.save(out)
    frames.append((t, im))
for p in d.glob("*.ppm"):
    stem = p.stem
    if not (png / f"{stem}.png").exists():
        Image.open(p).convert("RGB").save(png / f"{stem}.png")
    p.unlink()

# logo area: 120 x 120 around the screen centre, 2x, label below
BOX = (26, 100, 146, 220)
S = 2
CW, CH = (BOX[2] - BOX[0]) * S, (BOX[3] - BOX[1]) * S + 18
COLS = 12
rows = (len(frames) + COLS - 1) // COLS
sheet = Image.new("RGB", (COLS * CW, rows * CH), (40, 40, 40))
dr = ImageDraw.Draw(sheet)
for i, (t, im) in enumerate(frames):
    x, y = (i % COLS) * CW, (i // COLS) * CH
    sheet.paste(im.crop(BOX).resize((CW, CH - 18), Image.NEAREST), (x, y))
    dr.text((x + 4, y + CH - 15), f"{t} ms" if t != "after" else "after done()", fill=(230, 230, 230))
sheet.save(d / "contact.png")
print(f"{len(frames)} frames -> {png}, contact sheet {d / 'contact.png'}")

# last frame of the splash = screensaver logo, centred
brand = pathlib.Path("build/logos/bb_brand_96.png")
if brand.exists():
    logo = Image.open(brand).convert("RGBA")
    want = Image.new("RGB", frames[-2][1].size, (0, 0, 0))
    want.paste(logo, ((want.width - logo.width) // 2, (want.height - logo.height) // 2), logo)
    diff = np.abs(np.asarray(want, dtype=int) - np.asarray(frames[-2][1], dtype=int))
    ok = diff.max() <= 12  # RGB565 steps of 8 plus rounding at anti-aliased pixels
    print(f"{'ok  ' if ok else 'FAIL'}: last frame ({frames[-2][0]} ms) = screensaver logo, max difference {diff.max()}")
    if not ok:
        sys.exit(1)
else:
    print(f"(no {brand}: last frame not compared with the screensaver logo)")
