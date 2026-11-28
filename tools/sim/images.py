# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
"""Turns the PPM images of the simulator into PNG (1x and 3x), builds an overview page and copies the images the
documentation shows.

Usage: images.py <ppm folder> <image folder> [<docs image folder>]
"""
import html
import pathlib
import shutil
import sys

from PIL import Image

TITLES = {
    "01": "Home page, PC off",
    "02": "Queue empty (through the footer)",
    "03": "Plus position 1: choose a system",
    "03b": "Omarchy at position 1, below it plus position 2",
    "03c": "Home page: Omarchy next",
    "04": "Tap on Windows while the PC is off: countdown",
    "05": "The box wakes the PC (Wake-on-LAN)",
    "06": "GRUB has fetched the choice",
    "07": "GRUB reports the start, back to the home page soon",
    "08": "Windows running, queue untouched",
    "09": "Tap on Bazzite while the PC runs: position 1",
    "10": "Queue with three entries",
    "11": "Hold and drag: reordered",
    "11b": "Swipe sideways",
    "11c": "Released: deleted",
    "11d": "Long queue",
    "11e": "Scrolled down to the plus",
    "12": "Settings (the rest is in the browser)",
    "15": "Set up Wi-Fi with a phone",
    "16": "Emergency keyboard",
    "17": "PC off: the box waits, it does not wake the PC on its own",
    "17b": "Next start from elsewhere: position 1 starts",
    "18": "The PC did not respond",
    "19": "Screensaver (dimmed on the device)",
    "20": "Four systems, SteamOS as a letter tile",
    "21": "Six systems as a grid, dot = next",
    "22": "Choice for the queue with six systems",
    "23": "Settings with six systems and language",
    "24": "Two PCs, PC list",
    "25": "Home page of the second PC",
    "26": "Countdown for the second PC",
    "27": "Back to the PC list",
    "28": "English, home page",
    "29": "English, queue",
    "30": "English, settings",
    "31": "English, countdown",
    "32": "English, PC list",
    "33": "Screensaver with two PCs",
    "34": "One tap: home page of the first PC",
    "35": "Test PC hidden: no PC list any more",
    "36": "Test PC starts, the display stays on the first PC",
    "37": "English, screensaver",
    "38": "English, queue with three entries",
}

# Images the documentation shows (README, docs/en, docs/de): docs name -> simulator image
DOCS = {
    "screen-home-de": "01-home-pc-off",
    "screen-home-en": "28-en-home",
    "screen-countdown-de": "04-countdown",
    "screen-countdown-en": "31-en-countdown",
    "screen-queue-de": "10-queue",
    "screen-queue-en": "38-en-queue",
    "screen-pcs-de": "24-pcs",
    "screen-pcs-en": "32-en-pcs",
    "screen-screensaver-de": "19-screensaver",
    "screen-screensaver-en": "37-en-screensaver",
}

ppm_dir = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
docs = pathlib.Path(sys.argv[3]) if len(sys.argv) > 3 else None
out.mkdir(parents=True, exist_ok=True)
cards = []
for ppm in sorted(ppm_dir.glob("*.ppm")):
    image = Image.open(ppm)
    image.save(out / f"{ppm.stem}.png")
    large = image.resize((image.width * 3, image.height * 3), Image.NEAREST)
    large.save(out / f"{ppm.stem}@3x.png")
    title = TITLES.get(ppm.stem.split("-")[0], ppm.stem)
    cards.append(
        f'<figure><img src="{ppm.stem}@3x.png" width="258" height="480" alt="{html.escape(title)}">'
        f"<figcaption>{html.escape(title)} <code>{html.escape(ppm.stem)}</code></figcaption></figure>"
    )

page = f"""<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>BootBox screens</title>
<style>
body{{margin:0;background:#060606;color:#F2EEE6;font:15px/1.5 system-ui,sans-serif}}
main{{max-width:1180px;margin:0 auto;padding:24px 16px}}
h1{{font-weight:600;letter-spacing:-.01em;margin:0 0 4px}}
p{{color:#A9A59C;margin:0 0 24px}}
.grid{{display:grid;grid-template-columns:repeat(auto-fill,minmax(270px,1fr));gap:28px}}
figure{{margin:0}}
img{{display:block;border:1px solid #2A2925;border-radius:14px;image-rendering:pixelated;max-width:100%;height:auto}}
figcaption{{color:#A9A59C;font-size:13px;margin-top:8px}}
code{{color:#6E6A62;font-size:12px}}
hr{{border:0;height:1px;background:linear-gradient(90deg,transparent,#EBD9A4,transparent);margin:0 0 24px}}
</style></head><body><main>
<h1>BootBox: the UI in the simulator</h1>
<p>Waveshare ESP32-C6-Touch-LCD-1.47, 172 x 320 pixels, shown three times larger. LVGL 9.5, the same code as the
firmware.</p>
<hr>
<div class="grid">{''.join(cards)}</div>
</main></body></html>"""
(out / "index.html").write_text(page, encoding="utf-8")
print(len(cards), "images")

if docs:
    docs.mkdir(parents=True, exist_ok=True)
    missing = [src for src in DOCS.values() if not (out / f"{src}.png").exists()]
    if missing:
        sys.exit("missing simulator images for the docs: " + ", ".join(missing))
    for name, src in DOCS.items():
        shutil.copyfile(out / f"{src}.png", docs / f"{name}.png")
    print(len(DOCS), "images copied to", docs)
