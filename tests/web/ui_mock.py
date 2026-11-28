#!/usr/bin/env python3
"""Check the web UI against the mock of the box API (Playwright, no box needed).

    python3 tests/web/ui_mock.py --out build/web-mock
    python3 tests/web/ui_mock.py --headless --out build/web-mock-headless

The mock (tests/web/mock_box.py) serves only the 1.0 API; any 0.x path or unknown request key counts as an error.
Two PCs, the second one a hidden test PC. Checked: no PC tabs unless asked for, favicon and brand logo, 2 s
countdown chosen, a tile starts a countdown that can be cancelled, the queue gets a system from the "+" row, the
default and the screensaver choice send the new setting names, the system editor saves a template, MAC learning
with a simulated GRUB start, hiding and showing the test PC, adding and removing a PC, Wi-Fi and setup buttons,
and the switch to English. Screenshots (phone width) in the output folder. With --headless the mock reports a box
without a display: then the display settings and the microSD note must be missing.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import pathlib
import sys
import time

from playwright.sync_api import sync_playwright

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from mock_box import MockBox  # noqa: E402

p = argparse.ArgumentParser()
p.add_argument("--out", default="build/web-mock")
p.add_argument("--headless", action="store_true", help="box without a display")
A = p.parse_args()
OUT = pathlib.Path(A.out)
OUT.mkdir(parents=True, exist_ok=True)

box = MockBox(display=not A.headless)
box.add_pc("Test-VM", mac="aa:bb:cc:dd:ee:02", ip="192.168.1.21", hidden=True)
box.start()
failures = []


def check(condition, text):
    print(("ok    " if condition else "FAIL  ") + text)
    if not condition:
        failures.append(text)


def wait_until(f, timeout=5.0):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            if f():
                return True
        except Exception:
            pass
        time.sleep(0.1)
    return False


with sync_playwright() as pw:
    b = pw.chromium.launch()
    s = b.new_page(viewport={"width": 390, "height": 844}, device_scale_factor=2, locale="de-DE")
    js_errors = []
    s.on("pageerror", lambda e: js_errors.append(str(e)))
    s.on("dialog", lambda d: d.accept())
    shot = lambda name: s.screenshot(path=str(OUT / f"{name}.png"), full_page=True)  # noqa: E731
    s.goto(box.url)
    s.wait_for_selector("#tiles .tile")
    s.wait_for_timeout(500)

    # --- start page
    check(s.locator("#pcs button").count() == 0, "hidden test PC: no PC tabs")
    check(s.locator("link[rel=icon]").count() == 1, "favicon set")
    check(s.locator("h1 svg.brand").count() == 1, "brand logo in the header")
    check(s.locator("#countdown button.on").inner_text() == "2 s", "countdown 2 s chosen")
    check(s.locator("#tiles .tile").count() == 3, "three system tiles")
    check(s.locator("h2").first.inner_text().lower() == "starten", "German texts")
    shot("1-start")
    visible = [s.locator("#" + i).is_visible() for i in ("screensaver-after", "screensaver", "screen-off", "brightness")]
    if A.headless:
        check(not any(visible), "without display: screensaver, display off and brightness hidden")
        check(s.locator("#countdown").is_visible() and s.locator("#language").is_visible(),
              "without display: countdown and language stay")
        check("microSD" not in s.locator("#box-info").text_content(), "without display: no microSD note")
    else:
        check(all(visible), "with display: display settings visible")
        check("microSD nein" in s.locator("#box-info").text_content(), "with display: microSD note")
        check(s.locator("#screensaver button.on").inner_text() == "gedimmt", "screensaver 'dimmed' chosen")
        s.locator("#screensaver button", has_text="Display aus").click()
        check(wait_until(lambda: {"screensaver_brightness": 0} in box.sent("/api/settings")),
              "screensaver 'display off' sends screensaver_brightness 0")
        check(wait_until(lambda: s.locator("#screensaver button.on").inner_text() == "Display aus"),
              "screensaver 'display off' shown as chosen")
        check(s.locator("#screen-off button.on").inner_text() == "20 s", "display off after 20 s chosen")
        s.locator("#screen-off button", has_text="1 min").click()
        check(wait_until(lambda: {"screen_off_s": 60} in box.sent("/api/settings")), "display off '1 min' sends screen_off_s 60")
        s.locator("#brightness").fill("40")
        s.locator("#brightness").dispatch_event("change")
        check(wait_until(lambda: {"brightness": 40} in box.sent("/api/settings")), "brightness sends brightness")

    # --- start a system, countdown, cancel
    s.locator("#tiles .tile", has_text="Bazzite").click()
    check(wait_until(lambda: {"os": "bazzite"} in box.sent("/api/start")), "tile sends /api/start with os")
    check(wait_until(lambda: s.locator("#activity").is_visible()), "countdown panel shown")
    check(s.locator("#activity-title").inner_text().startswith("Start in"), "countdown title 'Start in ... s'")
    check(s.locator("#activity-text").inner_text() == "Bazzite", "countdown names the target")
    shot("2-countdown")
    s.locator("#cancel").click()
    check(wait_until(lambda: box.sent("/api/cancel")), "cancel sends /api/cancel")
    check(wait_until(lambda: not s.locator("#activity").is_visible()), "countdown panel gone after cancel")
    check(box.status(0)["state"]["result"] == "cancelled", "mock: result cancelled")

    # --- queue
    s.locator("#queue li.plus").click()
    s.locator("#queue li.pick button", has_text="Omarchy").click()
    check(wait_until(lambda: {"queue": ["omarchy"]} in box.sent("/api/queue")), "'+' row sends /api/queue")
    check(wait_until(lambda: s.locator("#tiles .tile", has_text="Omarchy").locator("small").inner_text()
                     == "als Nächstes"), "tile marks the queue head 'als Nächstes'")
    check(wait_until(lambda: s.locator("#queue li b").first.inner_text() == "Omarchy"), "queue shows Omarchy")
    # PC is on: a tile puts the system at position 1
    box.pcs[0]["power"] = "on"
    s.wait_for_timeout(1700)
    s.locator("#tiles .tile", has_text="Windows").click()
    check(wait_until(lambda: s.locator("#toast").is_visible() and "Platz 1" in s.locator("#toast").inner_text()),
          "running PC: start shows 'next start' hint (result queued)")
    check(wait_until(lambda: box.status(0)["state"]["queue"] == ["windows", "omarchy"]), "mock: windows at position 1")
    shot("3-queue")
    box.pcs[0]["power"] = "off"

    # --- default system
    s.locator("#default button", has_text="Bazzite").click()
    check(wait_until(lambda: {"default": "bazzite", "pc": 0} in box.sent_with_pc("/api/settings")),
          "default sends default with pc")

    # --- system editor
    s.locator("#systems-box summary").click()
    s.locator("#template").select_option("ubuntu")
    s.locator("#sys-add").click()
    check(s.locator("#systems .sys").count() == 4, "template adds a fourth system")
    s.locator("#sys-save").click()
    check(wait_until(lambda: box.sent("/api/systems")), "save sends /api/systems")
    last = (box.sent("/api/systems") or [{}])[-1]
    check([x.get("id") for x in last.get("systems", [])] == ["windows", "omarchy", "bazzite", "ubuntu"]
          and last.get("default") == "bazzite", "systems with id and default")
    check(all(set(x) == {"id", "name", "logo", "color", "efi"} for x in last.get("systems", [])),
          "system fields id, name, logo, color, efi")
    check(wait_until(lambda: s.locator("#tiles .tile").count() == 4), "four tiles after saving")
    shot("4-systems")
    s.locator("#systems-box summary").click()

    # --- PC and GRUB: learn the MAC through a simulated GRUB start
    s.locator("summary", has_text="PC und GRUB").click()
    s.wait_for_timeout(300)
    s.locator("#learn").click()
    check(wait_until(lambda: {"pc": 0} in box.sent_with_pc("/api/pcs/learn")), "learn sends /api/pcs/learn")
    check(wait_until(lambda: "Warte auf den ersten Start" in s.locator("#grub-info").inner_text()),
          "learning shown in the GRUB info")
    box.pcs[0]["mac"] = ""
    box.grub_boot("aa:bb:cc:dd:ee:09")
    check(wait_until(lambda: s.locator("#mac").input_value() == "aa:bb:cc:dd:ee:09"), "learned MAC shown")
    check(wait_until(lambda: "vor " in s.locator("#grub-info").inner_text()), "GRUB report shown ('vor ... s')")
    check(wait_until(lambda: s.locator("#dot.on").count() == 1), "status dot on after the start")
    s.locator("#pc-name").fill("Gaming-PC 2")
    s.locator("#pc-save").click()
    check(wait_until(lambda: any(j.get("name") == "Gaming-PC 2" for j in box.sent("/api/pcs/update"))),
          "save sends /api/pcs/update with name")
    check(s.locator("#grub-download").get_attribute("href") == "/grub.cfg?pc=0", "grub.cfg link for PC 0")

    # --- hidden test PC
    check(s.locator("#show-hidden").inner_text() == "Ausgeblendete PCs zeigen (1)", "note about 1 hidden PC")
    s.locator("#show-hidden").click()
    check(wait_until(lambda: s.locator("#pcs button").count() == 2), "on request: two tabs")
    check("(Test)" in s.locator("#pcs button").nth(1).inner_text(), "test PC marked (Test)")
    s.locator("#pcs button").nth(1).click()
    check(wait_until(lambda: s.locator("#hide").is_checked()), "'hide' ticked for the test PC")
    shot("5-test-pc")
    s.locator("#hide").uncheck()
    check(wait_until(lambda: {"hidden": False, "pc": 1} in box.sent_with_pc("/api/pcs/update")),
          "unticking sends hidden=false for PC 1")
    check(wait_until(lambda: not s.locator("#show-hidden").is_visible()), "nothing hidden any more: no note")
    check(s.locator("#pcs button").count() == 2 and "(Test)" not in s.locator("#pcs button").nth(1).inner_text(),
          "shown PC has a normal tab")
    shot("6-shown")

    # --- add and remove a PC
    s.locator("#pc-new-name").fill("Workbench")
    s.locator("#pc-add").click()
    check(wait_until(lambda: {"name": "Workbench"} in box.sent("/api/pcs/add")), "add sends /api/pcs/add")
    check(wait_until(lambda: s.locator("#pcs button").count() == 3 and "on" in
                     (s.locator("#pcs button").nth(2).get_attribute("class") or "")), "new PC chosen as third tab")
    s.locator("#pc-remove").click()
    check(wait_until(lambda: {"pc": 2} in box.sent_with_pc("/api/pcs/remove")), "remove sends /api/pcs/remove")
    check(wait_until(lambda: s.locator("#pcs button").count() == 2), "two tabs after removing")

    # --- network and firmware
    s.locator("summary", has_text="Netz und Firmware").click()
    s.locator("#scan").click()
    check(wait_until(lambda: s.locator("#ssid").input_value() == "HomeNet"), "scan fills the strongest network")
    s.locator("#password").fill("secret")
    s.locator("#wifi-save").click()
    check(wait_until(lambda: {"ssid": "HomeNet", "password": "secret"} in box.sent("/api/wifi")),
          "connect sends /api/wifi with ssid and password")
    s.locator("#setup").click()
    check(wait_until(lambda: box.sent("/api/setup/start")), "setup button sends /api/setup/start")
    check(wait_until(lambda: "BootBox-0000" in s.locator("#toast").inner_text()), "setup hint names the access point")
    s.locator("#restart").click()
    check(wait_until(lambda: box.restarts == 1), "restart sends /api/restart")
    check("Version 1.0.0-mock" in s.locator("#box-info").inner_text(), "box info with version")
    shot("7-network")

    # --- English
    s.locator("#language button", has_text="English").click()
    check(wait_until(lambda: {"language": "en"} in box.sent("/api/settings")), "language sends language en")
    check(wait_until(lambda: s.locator("h2").first.inner_text().lower() == "start"), "English texts after the switch")
    check(s.evaluate("document.documentElement.lang") == "en", "html lang en")
    check(s.locator("summary", has_text="Network and firmware").count() == 1, "English section title")
    if not A.headless:
        check("microSD no" in s.locator("#box-info").text_content(), "English microSD note")
        check(s.locator("#screensaver button.on").inner_text() == "display off", "English screensaver choice")
    s.locator("summary", has_text="Network and firmware").click()
    s.evaluate("window.scrollTo(0, 0)")
    shot("8-english")
    s.locator("#systems-box summary").click()
    box.pcs[0]["power"] = "off"  # PC off again: a tile starts a countdown
    s.wait_for_timeout(1700)
    s.locator("#tiles .tile", has_text="Windows").click()
    check(wait_until(lambda: s.locator("#activity-title").inner_text().startswith("Start in")),
          "English countdown title")
    shot("9-english-countdown")
    s.locator("#cancel").click()
    b.close()

box.stop()
check(not js_errors, "no JavaScript errors" + (": " + "; ".join(js_errors) if js_errors else ""))
check(not box.problems, "only 1.0 API names used" + (": " + "; ".join(box.problems) if box.problems else ""))
print(f"{len(failures)} failures")
sys.exit(1 if failures else 0)
