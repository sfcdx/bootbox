#!/usr/bin/env python3
"""M4: set up a fresh box with the browser only (Playwright).

Against the mock (no box, runs anywhere):

    python3 tests/web/setup_wizard.py --mock --out build/setup-mock            (German and English)

Against a real box (on a computer that is connected to the box's access point "BootBox-XXXX"):

    WIFI_PASSWORD=... python3 tests/web/setup_wizard.py --ssid MyWiFi --name Gaming-PC --ip 192.168.1.20 --out build/setup

Checked: the box's DNS points every name at 192.168.4.1 (real box only), a captive portal probe (Android) leads to
the assistant, then every step: language, Wi-Fi, PC with "learn MAC", systems, grub.cfg and the connection test,
and the end with the access point switched off. With a real box someone has to start the PC with GRUB as soon as
"WAITING_FOR_GRUB" appears; the mock plays GRUB itself and checks what the page sent. Screenshots for each step.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import os
import pathlib
import socket
import struct
import sys

from playwright.sync_api import sync_playwright

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from mock_box import MockBox  # noqa: E402

p = argparse.ArgumentParser()
p.add_argument("--mock", action="store_true", help="run against tests/web/mock_box.py instead of a real box")
p.add_argument("--ssid", help="Wi-Fi the box joins (real box; the mock offers HomeNet)")
p.add_argument("--name", default="Gaming-PC")
p.add_argument("--ip", default="192.168.1.20")
p.add_argument("--systems", default="windows,omarchy,bazzite")
p.add_argument("--lang", choices=["de", "en"], help="language to pick (default: de; with --mock both)")
p.add_argument("--out", default="build/setup")
A = p.parse_args()
if not A.mock and not A.ssid:
    p.error("--ssid is needed for a real box (or use --mock)")
OUT = pathlib.Path(A.out)
OUT.mkdir(parents=True, exist_ok=True)
PW = os.environ.get("WIFI_PASSWORD", "")
NAMES = {"windows": "Windows", "omarchy": "Omarchy", "bazzite": "Bazzite", "ubuntu": "Ubuntu", "fedora": "Fedora"}
MAC = "02:00:00:00:00:09"  # what the simulated GRUB reports (mock only)
# button and status texts of web/setup.html per language
UI = {
    "de": {"lang": "Deutsch", "next": "Weiter", "connected": "Verbunden", "learn": "MAC lernen lassen",
           "download": "grub.cfg laden", "grub_seen": "GRUB hat die Box erreicht", "finish": "Einrichtung beenden"},
    "en": {"lang": "English", "next": "Next", "connected": "Connected", "learn": "Learn MAC",
           "download": "Download grub.cfg", "grub_seen": "GRUB reached the box", "finish": "Finish setup"},
}


def dns_query(name):
    """A query straight to the box, returns the answered address"""
    q = struct.pack(">HHHHHH", 0x1234, 0x0100, 1, 0, 0, 0)
    for part in name.split("."):
        q += bytes([len(part)]) + part.encode()
    q += b"\0" + struct.pack(">HH", 1, 1)
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(3)
    s.sendto(q, ("192.168.4.1", 53))
    d, _ = s.recvfrom(512)
    return ".".join(str(b) for b in d[-4:]) if struct.unpack(">H", d[6:8])[0] == 1 else None


def run(lang, password):
    """One pass through the assistant, returns (passed, results)"""
    tx = UI[lang]
    out = OUT / lang if A.mock else OUT
    out.mkdir(parents=True, exist_ok=True)
    res = {"lang": lang}
    box = None
    ssid = A.ssid
    if A.mock:
        box = MockBox(setup=True).start()
        box.future_ip = box.url[len("http://"):-1]  # after joining the Wi-Fi the box is the mock itself
        ssid = "HomeNet"
        base, browser_args = box.url, []
    else:
        res["dns"] = dns_query("connectivitycheck.gstatic.com")
        base = "http://connectivitycheck.gstatic.com/"
        browser_args = ["--host-resolver-rules=MAP connectivitycheck.gstatic.com 192.168.4.1"]
    shot = lambda s, n: s.screenshot(path=str(out / f"{n}.png"), full_page=True)  # noqa: E731
    errors = []

    b = pw.chromium.launch(args=browser_args)
    s = b.new_page(viewport={"width": 390, "height": 844}, locale="de-DE" if lang == "de" else "en-US")
    s.on("pageerror", lambda e: errors.append(str(e)))
    # Android asks this address; the box redirects to the assistant
    s.goto(base + "generate_204")
    s.wait_for_selector("h2")
    res["redirected_to"] = s.url
    shot(s, "1-welcome")
    s.get_by_role("button", name=tx["lang"]).click()
    s.wait_for_timeout(300)
    s.get_by_role("button", name=tx["next"]).click()

    s.wait_for_selector(f"button.choice:has-text('{ssid}')", timeout=20000)
    shot(s, "2-wifi")
    s.locator(f"button.choice:has-text('{ssid}')").first.click()
    s.locator("input[type=password]").fill(password)
    s.get_by_role("button", name=tx["next"]).click()
    s.wait_for_selector(f"text={tx['connected']}", timeout=60000)
    shot(s, "2b-wifi-connected")
    res["wifi"] = s.locator(".status").inner_text()

    s.wait_for_selector(f"text={tx['learn']}", timeout=15000)
    fields = s.locator("input[type=text]")
    fields.nth(0).fill(A.name)
    s.get_by_role("button", name=tx["learn"]).click()
    fields.nth(2).fill(A.ip)
    shot(s, "3-pc")
    s.get_by_role("button", name=tx["next"]).click()

    s.wait_for_selector(".grid")
    # make the wanted choice whatever was chosen before (order = click order)
    wanted = A.systems.split(",")
    for k in NAMES:
        button = s.locator(f".grid button.choice:has-text('{NAMES[k]}')")
        if button.count() and "on" in (button.get_attribute("class") or "").split() and k != wanted[0]:
            button.click()
    for k in wanted:
        button = s.locator(f".grid button.choice:has-text('{NAMES[k]}')")
        if "on" not in (button.get_attribute("class") or "").split():
            button.click()
    shot(s, "4-systems")
    s.get_by_role("button", name=tx["next"]).click()

    s.wait_for_selector(f"text={tx['download']}")
    # like a person: click the link, the browser downloads the file
    with s.expect_download(timeout=20000) as dl:
        s.get_by_text(tx["download"]).click()
    dl.value.save_as(str(out / "grub.cfg"))
    cfg = (out / "grub.cfg").read_text()
    res["grub_cfg_menu"] = [z.split('"')[1] for z in cfg.splitlines() if z.startswith("menuentry")]
    res["grub_cfg_box"] = next((z for z in cfg.splitlines() if z.startswith("set bootbox=")), "")
    print("WAITING_FOR_GRUB", flush=True)
    if box:
        s.wait_for_timeout(500)
        res["grub_booted"] = box.grub_boot(MAC)
    s.wait_for_selector(f"text={tx['grub_seen']}", timeout=300000)
    shot(s, "5-grub")
    res["grub"] = s.locator(".status").inner_text()
    s.get_by_role("button", name=tx["next"]).click()

    s.wait_for_selector(f"text={tx['finish']}")
    shot(s, "6-done")
    res["done_address"] = s.locator("code").inner_text()
    s.get_by_role("button", name=tx["finish"]).click()
    s.wait_for_timeout(1500)
    if box:
        s.wait_for_selector("#tiles .tile", timeout=10000)  # the web UI of the box after the assistant
        res["after_finish"] = s.url
        shot(s, "7-web-ui")
    res["js_errors"] = errors
    b.close()

    ok = (res["redirected_to"].endswith("/setup") and tx["connected"] in res["wifi"]
          and tx["grub_seen"] in res["grub"] and not errors)
    if box:
        st = box.status(0)
        box.stop()
        res["mock"] = {"name": st["pcs"][0]["name"], "mac": st["pcs"][0]["mac"], "ip": st["pcs"][0]["ip"],
                       "systems": [x["id"] for x in st["systems"]], "default": st["state"]["default"],
                       "language": st["state"]["settings"]["language"], "setup": st["box"]["setup"],
                       "problems": box.problems}
        m = res["mock"]
        checks = {
            "PC name, IP and learned MAC stored": (m["name"], m["ip"], m["mac"]) == (A.name, A.ip, MAC),
            "systems in click order, first is the default": m["systems"] == wanted and m["default"] == wanted[0],
            "language stored": m["language"] == lang,
            "access point off (/api/setup/done)": m["setup"] is False,
            "grub.cfg lists the chosen systems": res["grub_cfg_menu"] == [NAMES[k] for k in wanted],
            "web UI opens at the box address": res.get("after_finish", "").startswith(box.url),
            "only 1.0 API names used": not m["problems"],
        }
        for text, good in checks.items():
            print(("ok    " if good else "FAIL  ") + f"{lang}: {text}")
            ok = ok and good
    else:
        ok = ok and res["dns"] == "192.168.4.1"
    return ok, res


passed = True
with sync_playwright() as pw:
    for lang in ([A.lang] if A.lang else ["de", "en"]) if A.mock else [A.lang or "de"]:
        good, res = run(lang, PW or ("secret" if A.mock else ""))
        print(json.dumps(res, ensure_ascii=False, indent=1))
        print(f"{lang}: " + ("PASSED" if good else "FAILED"), flush=True)
        passed = passed and good
print("PASSED" if passed else "FAILED")
sys.exit(0 if passed else 1)
