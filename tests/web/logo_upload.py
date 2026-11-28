#!/usr/bin/env python3
"""M3: upload a custom logo in the browser and give it to a system (Playwright).

    python3 tests/web/logo_upload.py --box <address-of-the-box> --out build/web
    python3 tests/web/logo_upload.py --mock --out build/logo-mock          (no box: tests/web/mock_box.py)

Makes a test image, uploads it through the system editor for the last system, saves, checks the API and the web
PNG, and on a real box with a display also the box's screenshot; then puts the old logo back.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import io
import json
import pathlib
import sys
import time
import urllib.request

from PIL import Image, ImageDraw
from playwright.sync_api import sync_playwright

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from mock_box import MockBox  # noqa: E402

p = argparse.ArgumentParser()
g = p.add_mutually_exclusive_group(required=True)
g.add_argument("--box", help="address of the box, e.g. 192.168.1.39")
g.add_argument("--mock", action="store_true")
p.add_argument("--out", default="build/web")
A = p.parse_args()
OUT = pathlib.Path(A.out)
OUT.mkdir(parents=True, exist_ok=True)
mock = MockBox().start() if A.mock else None
BASE = mock.url.rstrip("/") if mock else f"http://{A.box}"


def api(path, data=None):
    req = urllib.request.Request(BASE + path, data=json.dumps(data).encode() if data is not None else None,
                                 headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=8) as r:
        d = r.read()
        return json.loads(d) if r.headers.get_content_type() == "application/json" else d


# test image: orange circle with a white triangle, transparent border, not square
img = Image.new("RGBA", (300, 240), (0, 0, 0, 0))
z = ImageDraw.Draw(img)
z.ellipse((30, 0, 270, 240), fill=(255, 128, 0, 255))
z.polygon([(110, 60), (110, 180), (210, 120)], fill=(255, 255, 255, 255))
img.save(OUT / "testlogo.png")

before = api("/api/status")
old = before["systems"]
target = len(old) - 1
failures = []
with sync_playwright() as pw:
    b = pw.chromium.launch()
    s = b.new_page(viewport={"width": 420, "height": 900})
    js_errors = []
    s.on("pageerror", lambda e: js_errors.append(str(e)))
    s.goto(BASE + "/")
    s.wait_for_timeout(1500)
    s.locator("#systems-box summary").click()
    row = s.locator("#systems .sys").nth(target)
    row.locator("input[type=file]").set_input_files(str(OUT / "testlogo.png"))
    s.wait_for_function("() => document.querySelector('#systems .sys:last-child select').value.startsWith('custom')",
                        timeout=15000)
    logo = row.locator("select").input_value()
    s.locator("#sys-save").click()
    s.wait_for_timeout(2500)
    s.screenshot(path=str(OUT / "web-systems.png"), full_page=True)
    after = api("/api/status")
    if after["systems"][target]["logo"] != logo:
        failures.append(f"logo not stored: {after['systems'][target]['logo']}")
    png = api(f"/logo/{logo}.png")
    (OUT / "from-web.png").write_bytes(png)
    w = Image.open(io.BytesIO(png))
    if w.size != (88, 88) or w.convert("RGBA").getpixel((44, 44))[3] == 0:
        failures.append(f"web PNG wrong: {w.size}")
    s.goto(BASE + "/")
    s.wait_for_timeout(2000)
    s.screenshot(path=str(OUT / "web-start.png"))
    if not s.locator(f"img[src='/logo/{logo}.png']").count():
        failures.append("logo not on the start page of the web UI")
    b.close()
    if js_errors:
        failures.append("JS: " + "; ".join(js_errors))

orange = None
if not mock and after["box"].get("display", True):
    # display: box screenshot, the middle of the tile must be orange
    api("/api/debug/tap", {"x": 1, "y": 319, "ms": 40})  # wakes the display without triggering anything
    time.sleep(1.5)
    (OUT / "display.bmp").write_bytes(api("/api/screen"))
    d = Image.open(OUT / "display.bmp").convert("RGB")
    d.save(OUT / "display.png")
    tile_y = 34 + target * 84 + 38
    orange = sum(1 for x in range(20, 60) for y in range(tile_y - 18, tile_y + 18)
                 if d.getpixel((x, y))[0] > 200 and 90 < d.getpixel((x, y))[1] < 170 and d.getpixel((x, y))[2] < 60)
    if orange < 200:
        failures.append(f"display does not show the logo ({orange} orange pixels)")

# back to the old logo
api("/api/systems", {"systems": old, "default": before["state"]["default"]})
if mock:
    if api("/api/status")["systems"] != old:
        failures.append("old systems not restored")
    if mock.problems:
        failures.append("mock: " + "; ".join(mock.problems))
    mock.stop()
print(json.dumps({"logo": logo, "orange_pixels": orange, "failures": failures}, ensure_ascii=False))
print("PASSED" if not failures else "FAILED")
sys.exit(1 if failures else 0)
