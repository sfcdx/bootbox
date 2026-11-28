#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
"""GRUB theme of the BootBox: splash image with logo, menu with large system tiles side by side.

    python3 grub/theme/theme.py <target>      # target becomes the folder /bootbox in the memdisk of the BootBox GRUB

Creates in the target: splash.png, kopf.png (header logo), icons/<logo>.png (built-in logos as on the box, letter
tiles, UEFI), kachel_*.png and wahl_*.png (tile frames), theme-de.txt, theme-en.txt (menu after a key press),
keine-antwort-de.txt, keine-antwort-en.txt (box does not answer) and worksans-*.ttf for grub-mkfont.
The file names are part of the GRUB interface, unchanged since 0.9 so installed boot loaders keep working.
Colors and font as on the display of the box (firmware/components/ui/bb_ui.c, Work Sans). Dimensions for 1920x1080;
GRUB sets gfxmode=1920x1080,auto. Needs rsvg-convert, Pillow, fontTools (with Brotli for woff2).
"""
import math
import os
import string
import subprocess
import sys
from io import BytesIO

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BLACK = (0x06, 0x06, 0x06)
ONYX = (0x12, 0x12, 0x12)
SHEEN = (0x1C, 0x1B, 0x19)
EDGE = (0x2A, 0x29, 0x25)
TEXT = "#F2EEE6"
QUIET = "#A9A59C"
MUTED = "#6E6A62"
GOLD = (0xD9, 0xC0, 0x7E)
ERROR = "#E07A6A"

ICON = 128          # edge length of the system icons in the menu
SOURCE = 256        # icons are drawn twice as large, GRUB scales down to ICON
TILE_W, TILE_H, GAP = 216, 232, 28
CORNER = 24         # size of the corner images = inner padding of the tile
RADIUS = 18

# as in tools/gen-logos.sh: logo and its share of the tile (Arch is left out on purpose)
LOGOS = {"windows": 0.84, "ubuntu": 0.92, "fedora": 0.88, "debian": 0.92, "mint": 0.92, "popos": 0.92,
         "opensuse": 1.0, "bazzite": 1.0, "omarchy": 0.92, "nixos": 0.96, "manjaro": 0.84, "endeavouros": 1.0,
         "cachyos": 0.92, "linux": 0.96}

# UI texts of the GRUB menu (app UI: the German half stays German)
TEXTS = {
    "de": {"hint": "Pfeiltasten wählen, Enter startet", "start": "Start in %d s",
           "no_answer": "Die BootBox antwortet nicht. Wähle selbst oder warte auf den Standard."},
    "en": {"hint": "Arrow keys choose, Enter starts", "start": "Starting in %d s",
           "no_answer": "The BootBox is not answering. Choose yourself or wait for the default."},
}


def svg(path, edge):
    png = subprocess.run(["rsvg-convert", "-w", str(edge), "-h", str(edge), "-a", path], check=True,
                         capture_output=True).stdout
    return Image.open(BytesIO(png)).convert("RGBA")


def fit(image, edge, share):
    image = image.crop(image.getchannel("A").getbbox())  # only trim the empty margin, the shape stays (assets/os-logos/ORIGIN.md)
    target = edge * share
    scale = min(target / image.width, target / image.height)
    small = image.resize((max(1, round(image.width * scale)), max(1, round(image.height * scale))), Image.LANCZOS)
    canvas = Image.new("RGBA", (edge, edge), (0, 0, 0, 0))
    canvas.paste(small, ((edge - small.width) // 2, (edge - small.height) // 2), small)
    return canvas


def os_logo(name):
    if name == "omarchy":
        font = ImageFont.truetype(os.path.join(ROOT, "assets/os-logos/omarchy.ttf"), 900)
        mask = Image.new("L", (1800, 1800), 0)
        ImageDraw.Draw(mask).text((200, 200), "\ue900", font=font, fill=255)
        image = Image.new("RGBA", mask.size, (0x9E, 0xCE, 0x6A, 255))
        image.putalpha(mask)
        return image
    return svg(os.path.join(ROOT, f"assets/os-logos/{name}.svg"), 896)


def load_font(path, size):
    return ImageFont.truetype(path, size)


def letter_tile(char, regular):
    """Tile for systems without a built-in logo: first letter, like the letter tile on the box."""
    k = SOURCE
    image = Image.new("RGBA", (k, k), (0, 0, 0, 0))
    d = ImageDraw.Draw(image)
    d.rounded_rectangle((16, 16, k - 17, k - 17), radius=44, fill=EDGE + (255,))
    font = load_font(regular, 140)
    d.text((k / 2, k / 2 + 4), char, font=font, fill=GOLD + (255,), anchor="mm")
    return image


def gear():
    """Icon for the UEFI entry (firmware settings): plain gear in gold."""
    k = SOURCE * 4
    image = Image.new("RGBA", (k, k), (0, 0, 0, 0))
    d = ImageDraw.Draw(image)
    m = k / 2
    outer, inner, hole, teeth = k * 0.40, k * 0.31, k * 0.13, 8
    points = []
    for i in range(teeth * 4):
        angle = 2 * math.pi * i / (teeth * 4)
        r = outer if i % 4 in (1, 2) else inner
        points.append((m + r * math.cos(angle), m + r * math.sin(angle)))
    d.polygon(points, fill=GOLD + (255,))
    d.ellipse((m - inner * 0.92, m - inner * 0.92, m + inner * 0.92, m + inner * 0.92), fill=GOLD + (255,))
    d.ellipse((m - hole, m - hole, m + hole, m + hole), fill=(0, 0, 0, 0))
    return fit(image.resize((SOURCE, SOURCE), Image.LANCZOS), SOURCE, 0.78)


def frame(target, prefix, fill, edge, width):
    """Nine parts of a rounded frame for GRUB's pixmap_style (nw, n, ne, w, c, e, sw, s, se)."""
    f = 4  # draw at four times the size, then shrink: smooth rounding
    g = CORNER * 2 + 1
    big = Image.new("RGBA", (g * f, g * f), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle((0, 0, g * f - 1, g * f - 1), radius=RADIUS * f, fill=edge + (255,))
    s = width * f
    d.rounded_rectangle((s, s, g * f - 1 - s, g * f - 1 - s), radius=max(1, RADIUS * f - s), fill=fill + (255,))
    full = big.resize((g, g), Image.LANCZOS)
    e = CORNER
    parts = {"nw": (0, 0, e, e), "n": (e, 0, e + 1, e), "ne": (e + 1, 0, g, e),
             "w": (0, e, e, e + 1), "c": (e, e, e + 1, e + 1), "e": (e + 1, e, g, e + 1),
             "sw": (0, e + 1, e, g), "s": (e, e + 1, e + 1, g), "se": (e + 1, e + 1, g, g)}
    for n, box in parts.items():
        full.crop(box).save(os.path.join(target, f"{prefix}_{n}.png"), optimize=True)


def fonts(target):
    from fontTools.ttLib import TTFont
    from fontTools.varLib import instancer
    paths = {}
    for name, weight in (("regular", 400), ("semibold", 600)):
        f = TTFont(os.path.join(ROOT, "assets/fonts/worksans.woff2"))
        if "fvar" in f:
            f = instancer.instantiateVariableFont(f, {"wght": weight})
        f.flavor = None
        paths[name] = os.path.join(target, f"worksans-{name}.ttf")
        f.save(paths[name])
    return paths


def theme(language, no_answer):
    t = TEXTS[language]
    lines = [
        "# BootBox: generated by grub/theme/theme.py, do not edit by hand",
        'title-text: ""',
        'desktop-color: "#060606"',
        'terminal-font: "DejaVu Sans Mono Regular 18"',
        'terminal-left: "10%"', 'terminal-top: "10%"', 'terminal-width: "80%"', 'terminal-height: "80%"',
        "",
        "+ image { left = 50%-48 top = 17% width = 96 height = 96 file = \"kopf.png\" }",
        "+ label { left = 0 top = 17%+104 width = 100% height = 40 align = \"center\" text = \"BootBox\""
        " font = \"WorkSansSemiBold Regular 30\" color = \"" + TEXT + "\" }",
        "",
        "+ boot_menu {",
        f"    left = 4%  top = 50%-116  width = 92%  height = {TILE_H}",
        '    horizontal = "true"',
        f"    item_width = {TILE_W}  item_height = {TILE_H}  item_spacing = {GAP}",
        f"    icon_width = {ICON}  icon_height = {ICON}  item_icon_space = 18  item_padding = 0",
        '    item_font = "WorkSans Regular 22"  selected_item_font = "WorkSansSemiBold Regular 22"',
        f'    item_color = "{QUIET}"  selected_item_color = "{TEXT}"',
        '    item_pixmap_style = "kachel_*.png"  selected_item_pixmap_style = "wahl_*.png"',
        '    scrollbar = false',
        "}",
        "",
        "+ label { id = \"__timeout__\" left = 0 top = 50%+160 width = 100% height = 32 align = \"center\""
        f" visible = false text = \"{t['start']}\" font = \"WorkSansSemiBold Regular 22\" color = \"#D9C07E\" }}",
        "+ label { left = 0 top = 100%-90 width = 100% height = 28 align = \"center\""
        f" text = \"{t['hint']}\" font = \"WorkSans Regular 18\" color = \"{MUTED}\" }}",
    ]
    if no_answer:
        lines.append("+ label { left = 0 top = 50%-178 width = 100% height = 32 align = \"center\""
                     f" text = \"{t['no_answer']}\" font = \"WorkSans Regular 22\" color = \"{ERROR}\" }}")
    for line in lines:  # GRUB wants quotes on global properties (otherwise text menu and 10 s timeout)
        if ":" in line and not line.startswith(("#", "+", " ", "}")):
            assert line.split(":", 1)[1].strip().startswith('"'), line
    return "\n".join(lines) + "\n"


def main():
    target = sys.argv[1]
    icons = os.path.join(target, "icons")
    os.makedirs(icons, exist_ok=True)
    paths = fonts(target)

    for name, share in LOGOS.items():
        fit(os_logo(name), SOURCE, share).save(os.path.join(icons, f"{name}.png"), optimize=True)
    for c in string.ascii_lowercase + string.digits:
        # class buchstabe_<c> is part of the GRUB interface, unchanged since 0.9 so installed boot loaders keep working
        letter_tile(c.upper(), paths["semibold"]).save(os.path.join(icons, f"buchstabe_{c}.png"), optimize=True)
    gear().save(os.path.join(icons, "uefi.png"), optimize=True)

    brand = os.path.join(ROOT, "assets/brand/bootbox.svg")
    svg(brand, 96).save(os.path.join(target, "kopf.png"), optimize=True)  # GRUB draws images unscaled
    # splash: logo centred on black, GRUB fills the rest with the top-left colour (background_image -m center)
    splash = Image.new("RGBA", (480, 480), BLACK + (255,))
    logo = svg(brand, 240)
    splash.alpha_composite(logo, ((480 - logo.width) // 2, (480 - logo.height) // 2))
    splash.convert("RGB").save(os.path.join(target, "splash.png"), optimize=True)

    frame(target, "kachel", ONYX, EDGE, 2)
    frame(target, "wahl", SHEEN, GOLD, 4)
    for language in TEXTS:
        # file names are part of the GRUB interface, unchanged since 0.9 so installed boot loaders keep working
        with open(os.path.join(target, f"theme-{language}.txt"), "w", encoding="utf-8") as f:
            f.write(theme(language, False))
        with open(os.path.join(target, f"keine-antwort-{language}.txt"), "w", encoding="utf-8") as f:
            f.write(theme(language, True))
    print("Theme:", len(os.listdir(icons)), "icons in", target)


if __name__ == "__main__":
    main()
