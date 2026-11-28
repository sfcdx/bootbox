#!/usr/bin/env python3
"""Web flasher: check the choice of the variant (Playwright, no board).

    python3 tests/web/flasher_variants.py [--out build/flasher]
    python3 tests/web/flasher_variants.py --page release/flasher/index.html     (after tools/release-package.sh)

Without --page the test builds a release-like folder itself (build/flasher-site/): web/flasher/index.html with the
version filled in, both manifests as tools/release-package.sh writes them and four dummy parts each. Checked: the
manifests and parts are there, the default "with display" uses firmware/manifest.json, "without display" switches
to firmware/headless/manifest.json and shows the steps without a QR code, German and English, a link with
#headless picks the variant without a display at once, and the file names are the 1.0 release names
(bootbox-<v>[-headless]-factory.bin, -ota.bin). Screenshots in the output folder.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import pathlib
import sys

from playwright.sync_api import sync_playwright

ROOT = pathlib.Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser()
p.add_argument("--page", help="flasher page of a release package (default: build one from web/flasher/)")
p.add_argument("--out", default="build/flasher")
A = p.parse_args()
OUT = pathlib.Path(A.out)
OUT.mkdir(parents=True, exist_ok=True)
VERSION = "1.0.0-test"


def build_site(site):
    """Release-like flasher folder, same layout as tools/release-package.sh"""
    (site / "firmware/headless").mkdir(parents=True, exist_ok=True)
    (site / "index.html").write_text((ROOT / "web/flasher/index.html").read_text().replace("@VERSION@", VERSION))
    font = ROOT / "assets/fonts/worksans.woff2"
    (site / "worksans.woff2").write_bytes(font.read_bytes())
    parts = [("bootloader.bin", 0), ("partition-table.bin", 32768), ("ota_data_initial.bin", 61440),
             ("bootbox.bin", 131072)]
    for folder, title in (("firmware", "BootBox"), ("firmware/headless", "BootBox headless")):
        for name, _ in parts:
            (site / folder / name).write_bytes(b"\xe9" + name.encode())
        manifest = {"name": title, "version": VERSION, "new_install_prompt_erase": True,
                    "builds": [{"chipFamily": "ESP32-C6",
                                "parts": [{"path": n, "offset": o} for n, o in parts]}]}
        (site / folder / "manifest.json").write_text(json.dumps(manifest, indent=2))
    return site / "index.html"


PAGE = pathlib.Path(A.page).resolve() if A.page else build_site(ROOT / "build/flasher-site").resolve()
failures = []


def check(condition, text):
    print(("ok    " if condition else "FAIL  ") + text)
    if not condition:
        failures.append(text)


for folder in ("firmware", "firmware/headless"):
    m = PAGE.parent / folder / "manifest.json"
    parts = json.loads(m.read_text())["builds"][0]["parts"] if m.is_file() else []
    check(len(parts) == 4 and all((m.parent / x["path"]).is_file() for x in parts), f"{folder}: manifest and 4 parts")
html = PAGE.read_text()
check("-werk" not in html and "@VERSION@" not in html, "page: no 0.x file names, version filled in")

with sync_playwright() as pw:
    b = pw.chromium.launch()
    for lang in ("de", "en"):
        k = b.new_context(locale=lang, viewport={"width": 390, "height": 844})
        s = k.new_page()
        js_errors = []
        s.on("pageerror", lambda e: js_errors.append(str(e)))
        s.goto(PAGE.as_uri())
        s.wait_for_timeout(500)
        manifest = lambda: s.locator("#install").get_attribute("manifest")  # noqa: E731
        qr = s.locator(f"ol[data-{lang}] li.only-standard")
        without = s.locator(f"ol[data-{lang}] li.only-headless")
        esptool = s.locator(f"p[data-{lang}] code").last
        check(s.title() == ("BootBox installieren" if lang == "de" else "Install BootBox"), f"{lang}: page title")
        check(manifest() == "firmware/manifest.json", f"{lang}: default with display")
        other = "en" if lang == "de" else "de"
        check(s.locator(f"#variants [data-{lang}]").first.is_visible()
              and not s.locator(f"#variants [data-{other}]").first.is_visible(), f"{lang}: choice in one language only")
        check(qr.is_visible() and not without.is_visible(), f"{lang}: step with QR code visible")
        check(esptool.inner_text().endswith(f"bootbox-{VERSION}-factory.bin"), f"{lang}: esptool command, factory image")
        check(f"bootbox-{VERSION}-ota.bin" in s.locator(f"p.muted[data-{lang}] code").first.inner_text(),
              f"{lang}: update file name -ota.bin")
        s.screenshot(path=str(OUT / f"{lang}-standard.png"), full_page=True)
        s.locator("#variants input[value=headless]").check()
        s.wait_for_timeout(200)
        check(manifest() == "firmware/headless/manifest.json", f"{lang}: without display switches the manifest")
        check(without.is_visible() and not qr.is_visible(), f"{lang}: step without QR code visible")
        check(esptool.inner_text().endswith(f"bootbox-{VERSION}-headless-factory.bin"),
              f"{lang}: esptool command with the headless file")
        names = s.locator(f"p.only-headless[data-{lang}]")
        check(names.is_visible() and f"bootbox-{VERSION}-headless-factory.bin" in names.inner_text()
              and f"bootbox-{VERSION}-headless-ota.bin" in names.inner_text(), f"{lang}: headless file names shown")
        s.screenshot(path=str(OUT / f"{lang}-headless.png"), full_page=True)
        s.locator("#variants input[value=standard]").check()
        s.wait_for_timeout(200)
        check(manifest() == "firmware/manifest.json" and not names.is_visible(), f"{lang}: back to with display")
        s.goto(PAGE.as_uri() + "#headless")
        s.reload()
        s.wait_for_timeout(500)
        check(manifest() == "firmware/headless/manifest.json"
              and s.locator("#variants input[value=headless]").is_checked(), f"{lang}: #headless picks without display")
        check(not js_errors, f"{lang}: no JavaScript errors" + (": " + "; ".join(js_errors) if js_errors else ""))
        k.close()
    b.close()

print(f"{len(failures)} failures")
sys.exit(1 if failures else 0)
