"""Mock of the BootBox HTTP API 1.0 for the web UI tests (no box needed).

Implements the API as docs/en/api.md and veroeffentlichung/api-1.0.md describe it: the English paths, request keys
and response fields only. The old German paths of 0.x are not served (404) and are recorded as problems, like
every request key the box does not know, so a test fails when the web UI still uses a 0.x name.

    from mock_box import MockBox
    box = MockBox()                  # a configured box with one PC (setup=True: fresh box in the access point)
    box.start()                      # HTTP server on 127.0.0.1, random port; box.url is its address
    ...                              # box.requests: [(path, json)], box.problems: [text]
    box.stop()

The mock also serves the pages (web/index.html, /setup) and the GRUB interface (/boot.cfg, /gebootet/<id>,
/grub.cfg), so a test can play GRUB: box.grub_boot("aa:bb:..") fetches the choice and reports the start.

SPDX-License-Identifier: GPL-3.0-or-later
"""
import copy
import json
import pathlib
import threading
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = pathlib.Path(__file__).resolve().parents[2]

PC_MAX, SYSTEMS_MAX, QUEUE_MAX = 4, 6, 8
LOGO_RAW = 20 * 20 * 3 + 44 * 44 * 3 + 56 * 56 * 3  # three RGB565A8 images before the PNG (POST /api/logo)
LOGO_MAX = 32768

# Built-in templates (GET /api/templates), same order and values as the firmware
TEMPLATES = [
    ("windows", "Windows", "#0078d4", "/EFI/Microsoft/Boot/bootmgfw.efi"),
    ("ubuntu", "Ubuntu", "#e95420", "/EFI/ubuntu/shimx64.efi"),
    ("fedora", "Fedora", "#51a2da", "/EFI/fedora/shimx64.efi"),
    ("debian", "Debian", "#d70a53", "/EFI/debian/shimx64.efi"),
    ("arch", "Arch Linux", "#1793d1", "/EFI/systemd/systemd-bootx64.efi"),
    ("mint", "Linux Mint", "#87cf3e", "/EFI/ubuntu/shimx64.efi"),
    ("popos", "Pop!_OS", "#48b9c7", "/EFI/systemd/systemd-bootx64.efi"),
    ("opensuse", "openSUSE", "#73ba25", "/EFI/opensuse/shim.efi"),
    ("bazzite", "Bazzite", "#8f6df0", "/EFI/fedora/shimx64.efi"),
    ("steamos", "SteamOS", "#1a9fff", "/EFI/steamos/steamcl.efi"),
    ("omarchy", "Omarchy", "#9ece6a", "/EFI/limine/limine_x64.efi"),
    ("nixos", "NixOS", "#7ebae4", "/EFI/systemd/systemd-bootx64.efi"),
    ("manjaro", "Manjaro", "#35bf5c", "/EFI/Manjaro/grubx64.efi"),
    ("endeavouros", "EndeavourOS", "#7f3fbf", "/EFI/systemd/systemd-bootx64.efi"),
    ("cachyos", "CachyOS", "#00c2a8", "/EFI/limine/limine_x64.efi"),
    ("linux", "Linux", "#d9c07e", "/EFI/BOOT/BOOTX64.EFI"),
]
TEMPLATES = [{"id": i, "name": n, "logo": i, "color": c, "efi": e} for i, n, c, e in TEMPLATES]
BUILTIN_LOGOS = ["windows", "ubuntu", "fedora", "debian", "mint", "popos", "opensuse", "bazzite", "omarchy", "nixos",
                 "manjaro", "endeavouros", "cachyos", "linux"]

# Request keys per POST path (JSON body). Paths without an entry take no JSON (raw body or nothing).
KEYS = {
    "/api/start": {"os", "immediate", "pc"},
    "/api/cancel": {"pc"},
    "/api/queue": {"queue", "pc"},
    "/api/queue/insert": {"os", "position", "pc"},
    "/api/settings": {"default", "brightness", "screensaver_s", "countdown_s", "grub_timeout_s", "language",
                      "screensaver_brightness", "screen_off_s", "pc"},
    "/api/systems": {"systems", "default", "pc"},
    "/api/pcs/update": {"name", "mac", "ip", "hidden", "pc"},
    "/api/pcs/add": {"name", "hidden"},
    "/api/pcs/remove": {"pc"},
    "/api/pcs/learn": {"pc"},
    "/api/wifi": {"ssid", "password"},
    "/api/setup/start": set(),
    "/api/setup/done": set(),
    "/api/factory-reset": set(),
    "/api/restart": set(),
    "/api/debug/tap": {"x", "y", "x2", "y2", "ms"},
    "/api/debug/fault": {"kind", "seconds", "ms"},
}
SYSTEM_KEYS = {"id", "name", "logo", "color", "efi"}
# Paths of 0.x: the box keeps them as undocumented aliases until 1.1, the web UI must not use them
LEGACY = {"/api/starten", "/api/abbrechen", "/api/warteschlange", "/api/warteschlange/neu", "/api/einstellungen",
          "/api/systeme", "/api/vorlagen", "/api/geraet", "/api/pcs/neu", "/api/pcs/entfernen", "/api/pcs/lernen",
          "/einrichtung", "/api/einrichtung/starten", "/api/einrichtung/fertig", "/api/zuruecksetzen", "/api/wlan",
          "/api/wlan/netze", "/api/neustart", "/api/bildschirm", "/api/diagnose/tippen", "/api/diagnose/stoerung"}
NETWORKS = [{"ssid": "HomeNet", "rssi": -48}, {"ssid": "Neighbour", "rssi": -77}]


def template(i):
    return copy.deepcopy(next(t for t in TEMPLATES if t["id"] == i))


class Problem(Exception):
    """400 with {"ok":false,"error":...}"""


class MockBox:
    def __init__(self, setup=False, display=True, ip="192.168.1.39", countdown_s=2, language="de"):
        self.lock = threading.RLock()
        self.display = display
        self.requests = []  # (path, json or byte count)
        self.problems = []  # 0.x paths, unknown keys, malformed requests
        self.log = []  # newest first
        self.t0 = time.monotonic()
        self.settings = {"brightness": 70, "screensaver_s": 60, "countdown_s": countdown_s, "grub_timeout_s": 1,
                         "language": language, "screensaver_brightness": 10, "screen_off_s": 20}
        self.custom = {}  # custom<N> -> PNG
        self.setup = setup  # access point for the assistant is on
        self.wifi = "" if setup else "HomeNet"
        self.box_ip = "" if setup else ip
        self.future_ip = ip  # address after POST /api/wifi in setup mode
        self.restarts = 0
        self.pcs = []
        if setup:
            self.pcs.append(self.new_pc("PC", [template("windows")]))
        else:
            self.pcs.append(self.new_pc("Gaming-PC", [template(i) for i in ("windows", "omarchy", "bazzite")],
                                        "aa:bb:cc:dd:ee:01", "192.168.1.20"))
        self.learning = -1
        self.server = None

    # ------------------------------------------------------------------ state

    def new_pc(self, name, systems, mac="", ip="", hidden=False):
        return {"name": name, "mac": mac, "ip": ip, "hidden": hidden, "systems": systems, "default": systems[0]["id"],
                "queue": [], "power": "off", "phase": "idle", "target": None, "countdown_end": 0, "phase_since": 0,
                "running": None, "fetched": None, "result": "none", "result_seq": 0, "grub_at": None}

    def add_pc(self, name, systems=None, mac="", ip="", hidden=False):
        """Test helper: another PC (e.g. a hidden test PC)"""
        with self.lock:
            sys = [template(i) for i in (systems or ("windows", "omarchy", "bazzite"))]
            self.pcs.append(self.new_pc(name, sys, mac, ip, hidden))
            return len(self.pcs) - 1

    def now(self):
        return time.monotonic()

    def tx(self, de, en):
        return en if self.settings["language"] == "en" else de

    def note(self, text):
        self.log.insert(0, {"time": time.strftime("%H:%M:%S"), "text": text})
        del self.log[40:]

    def problem(self, text):
        self.problems.append(text)

    def ids(self, p):
        return [s["id"] for s in p["systems"]]

    def set_phase(self, p, phase):
        p["phase"] = phase
        p["phase_since"] = self.now()

    def result(self, p, r):
        p["result"] = r
        p["result_seq"] += 1

    def tick(self):
        for p in self.pcs:
            if p["phase"] == "countdown" and self.now() >= p["countdown_end"]:
                self.set_phase(p, "waking")
                self.note(self.tx(f"Wecke {p['name']}", f"Waking {p['name']}"))
            elif p["phase"] == "waking" and self.now() - p["phase_since"] > 180:
                self.result(p, "no_answer")
                self.set_phase(p, "idle")
                p["target"] = None
            elif p["phase"] == "fetched" and self.now() - p["phase_since"] > 30:
                self.set_phase(p, "idle")

    def next_os(self, p):
        if p["phase"] != "idle" and p["target"]:
            return p["target"]
        return p["queue"][0] if p["queue"] else p["default"]

    def status_line(self, p):
        name_of = {s["id"]: s["name"] for s in p["systems"]}
        if p["phase"] == "countdown":
            return self.tx(f"Start in {self.countdown(p)} s", f"Start in {self.countdown(p)} s")
        if p["phase"] == "waking":
            return self.tx(f"Wecke {p['name']} ...", f"Waking {p['name']} ...")
        if p["phase"] == "fetched":
            return self.tx(f"Startet {name_of.get(p['target'], '-')}", f"Starting {name_of.get(p['target'], '-')}")
        if p["power"] == "on":
            if p["running"]:
                return self.tx(f"Läuft: {name_of.get(p['running'])}", f"Running: {name_of.get(p['running'])}")
            return self.tx(f"{p['name']} läuft", f"{p['name']} is on")
        if p["power"] == "off":
            return self.tx(f"{p['name']} ist aus", f"{p['name']} is off")
        return self.tx(f"Suche {p['name']}", f"Looking for {p['name']}")

    def countdown(self, p):
        if p["phase"] != "countdown":
            return 0
        return max(0, int(p["countdown_end"] - self.now() + 0.999))

    def status(self, pc):
        """GET /api/status?pc=N, shape as in the spec"""
        self.tick()
        p = self.pcs[pc]
        running = p["running"] if p["power"] == "on" else None
        return {
            "box": {"version": "1.0.0-mock", "ip": self.box_ip, "wifi": self.wifi, "rssi": -50 if self.wifi else 0,
                    "clock": time.strftime("%H:%M"), "sd": False, "setup": self.setup,
                    "uptime_s": int(self.now() - self.t0), "ap": "BootBox-0000", "display": self.display,
                    "screensaver": False, "touches": {"n": 0, "x": -1, "y": -1, "ago_s": -1}},
            "pcs": [{"pc": i, "name": q["name"], "mac": q["mac"], "ip": q["ip"], "power": q["power"],
                     "phase": q["phase"], "running": q["running"] if q["power"] == "on" else None,
                     "next": self.next_os(q), "learning": self.learning == i, "hidden": q["hidden"]}
                    for i, q in enumerate(self.pcs)],
            "state": {"pc": pc, "name": p["name"], "status": self.status_line(p), "phase": p["phase"],
                      "target": p["target"], "countdown": self.countdown(p), "power": p["power"], "running": running,
                      "next": self.next_os(p), "default": p["default"], "result": p["result"],
                      "result_seq": p["result_seq"],
                      "grub_ago_s": None if p["grub_at"] is None else int(self.now() - p["grub_at"]),
                      "queue": list(p["queue"]),
                      "settings": dict(self.settings, default=p["default"]), "hidden": p["hidden"]},
            "systems": copy.deepcopy(p["systems"]),
        }

    # ------------------------------------------------------------------ API

    def pc_of(self, j, query=None):
        pc = j.get("pc", (query or {}).get("pc", 0))
        try:
            pc = int(pc)
        except (TypeError, ValueError):
            pc = -1
        if not 0 <= pc < len(self.pcs):
            raise Problem(self.tx("Diesen PC gibt es nicht", "No such PC"))
        return pc

    def check_keys(self, path, j):
        allowed = KEYS.get(path)
        if allowed is None:
            return
        if not isinstance(j, dict):
            self.problem(f"{path}: JSON object expected")
            raise Problem("JSON expected")
        for k in j:
            if k not in allowed:
                self.problem(f"{path}: unknown key {k!r}")

    def post(self, path, j, raw):
        """Handles one POST, returns the JSON answer or raises Problem"""
        if path == "/api/logo":
            return self.upload_logo(raw)
        if path == "/api/ota":
            if not raw:
                raise Problem("size does not fit")
            self.note("Firmware update")
            return {"ok": True}
        self.check_keys(path, j)
        if path == "/api/start":
            pc = self.pc_of(j)
            p = self.pcs[pc]
            os_ = j.get("os")
            if os_ not in self.ids(p):
                raise Problem(self.tx("unbekanntes System", "unknown system"))
            immediate = j.get("immediate") is True
            if p["phase"] in ("waking", "fetched"):
                return {"ok": True, "result": "busy"}
            if p["power"] == "on" and p["phase"] != "countdown":
                if p["queue"][:1] == [os_]:
                    return {"ok": True, "result": "queued"}
                if len(p["queue"]) >= QUEUE_MAX:
                    return {"ok": True, "result": "full"}
                p["queue"].insert(0, os_)
                return {"ok": True, "result": "queued"}
            p["target"] = os_
            wait = 0 if immediate else self.settings["countdown_s"]
            p["countdown_end"] = self.now() + wait
            self.set_phase(p, "countdown")
            self.note(self.tx(f"{p['name']}: {os_} gewählt", f"{p['name']}: {os_} chosen"))
            self.tick()
            return {"ok": True, "result": "countdown"}
        if path == "/api/cancel":
            p = self.pcs[self.pc_of(j)]
            if p["phase"] != "idle":
                self.result(p, "cancelled")
                self.set_phase(p, "idle")
                p["target"] = None
                self.note(self.tx("Abgebrochen", "Cancelled"))
            return {"ok": True}
        if path == "/api/queue":
            pc = self.pc_of(j)
            q = j.get("queue")
            if not isinstance(q, list):
                raise Problem("queue expected")
            self.pcs[pc]["queue"] = [o for o in q if o in self.ids(self.pcs[pc])][:QUEUE_MAX]
            return {"ok": True}
        if path == "/api/queue/insert":
            p = self.pcs[self.pc_of(j)]
            if j.get("os") not in self.ids(p):
                raise Problem(self.tx("unbekanntes System", "unknown system"))
            if len(p["queue"]) >= QUEUE_MAX:
                raise Problem(self.tx("Warteschlange voll", "Queue full"))
            pos = j.get("position", 0)
            idx = pos - 1 if isinstance(pos, int) and 0 < pos <= len(p["queue"]) else len(p["queue"])
            p["queue"].insert(idx, j["os"])
            return {"ok": True}
        if path == "/api/settings":
            pc = self.pc_of(j) if "default" in j else None
            if pc is not None and j["default"] in self.ids(self.pcs[pc]):
                self.pcs[pc]["default"] = j["default"]
            for k, lo, hi in (("brightness", 5, 100), ("screensaver_s", 0, 3600), ("countdown_s", 0, 30),
                              ("grub_timeout_s", 0, 30), ("screensaver_brightness", 0, 100),
                              ("screen_off_s", 0, 3600)):
                if isinstance(j.get(k), (int, float)) and not isinstance(j.get(k), bool):
                    self.settings[k] = int(min(hi, max(lo, j[k])))
            if isinstance(j.get("language"), str):
                self.settings["language"] = "en" if j["language"] == "en" else "de"
            return {"ok": True}
        if path == "/api/systems":
            pc = self.pc_of(j)
            sys = j.get("systems")
            if not isinstance(sys, list):
                raise Problem("systems expected")
            if not 1 <= len(sys) <= SYSTEMS_MAX:
                raise Problem(self.tx("Höchstens 6 Systeme", "At most 6 systems"))
            clean = []
            for s in sys:
                for k in s:
                    if k not in SYSTEM_KEYS:
                        self.problem(f"/api/systems: unknown system key {k!r}")
                s = {k: str(s.get(k, "")) for k in SYSTEM_KEYS}
                if not s["id"] or not all(c in "abcdefghijklmnopqrstuvwxyz0123456789_-" for c in s["id"]) \
                        or len(s["id"]) > 15 or any(c["id"] == s["id"] for c in clean):
                    raise Problem(self.tx("Kennung ungültig", "ID invalid"))
                if not s["name"]:
                    raise Problem(self.tx("Name fehlt", "Name missing"))
                clean.append({k: s[k] for k in ("id", "name", "logo", "color", "efi")})
            p = self.pcs[pc]
            p["systems"] = clean
            ids = self.ids(p)
            p["default"] = j.get("default") if j.get("default") in ids else ids[0]
            p["queue"] = [o for o in p["queue"] if o in ids]
            return {"ok": True}
        if path == "/api/pcs/update":
            p = self.pcs[self.pc_of(j)]
            if isinstance(j.get("hidden"), bool):
                if j["hidden"] and not any(not q["hidden"] for q in self.pcs if q is not p):
                    raise Problem(self.tx("Ein PC muss sichtbar bleiben", "One PC must stay visible"))
                p["hidden"] = j["hidden"]
            if isinstance(j.get("mac"), str) and j["mac"]:
                m = j["mac"].lower().replace("-", ":")
                if len(m.split(":")) != 6 or not all(len(x) == 2 and all(c in "0123456789abcdef" for c in x)
                                                     for x in m.split(":")):
                    raise Problem(self.tx("MAC unlesbar", "MAC unreadable"))
                p["mac"] = m
            elif j.get("mac") == "":
                p["mac"] = ""
            if isinstance(j.get("ip"), str):
                p["ip"] = j["ip"]
            if isinstance(j.get("name"), str):
                if not j["name"]:
                    raise Problem(self.tx("Name fehlt", "Name missing"))
                p["name"] = j["name"][:23]
            return {"ok": True}
        if path == "/api/pcs/add":
            if len(self.pcs) >= PC_MAX:
                raise Problem(self.tx("Höchstens 4 PCs", "At most 4 PCs"))
            pc = self.add_pc(j.get("name") or "PC", ("windows",), hidden=j.get("hidden") is True)
            return {"ok": True, "pc": pc}
        if path == "/api/pcs/remove":
            pc = self.pc_of(j)
            if len(self.pcs) <= 1:
                raise Problem(self.tx("Der letzte PC bleibt", "The last PC stays"))
            del self.pcs[pc]
            self.learning = -1 if self.learning == pc else self.learning - (self.learning > pc)
            return {"ok": True}
        if path == "/api/pcs/learn":
            pc = j.get("pc", -1)
            self.learning = pc if isinstance(pc, int) and 0 <= pc < len(self.pcs) else -1
            return {"ok": True}
        if path == "/api/wifi":
            if not isinstance(j.get("ssid"), str) or not j["ssid"]:
                raise Problem("ssid missing")
            ssid = j["ssid"]

            def connected():
                with self.lock:
                    self.wifi, self.box_ip = ssid, self.future_ip
            threading.Timer(1.0, connected).start()  # the box joins the network a moment later
            return {"ok": True}
        if path == "/api/setup/start":
            self.setup = True
            return {"ok": True}
        if path == "/api/setup/done":
            self.setup = False
            return {"ok": True}
        if path in ("/api/restart", "/api/factory-reset"):
            self.restarts += 1
            return {"ok": True}
        if path in ("/api/debug/tap", "/api/debug/fault"):
            return {"ok": True}
        raise KeyError(path)

    def upload_logo(self, raw):
        if not raw or len(raw) > LOGO_MAX:
            raise Problem(self.tx("Größe passt nicht", "Size does not fit"))
        png = raw[LOGO_RAW:]
        if not png.startswith(b"\x89PNG\r\n\x1a\n"):
            self.problem(f"/api/logo: no PNG after {LOGO_RAW} bytes of RGB565A8 images ({len(raw)} bytes)")
            raise Problem(self.tx("Bild unlesbar", "Image unreadable"))
        n = 1
        while f"custom{n}" in self.custom:
            n += 1
        self.custom[f"custom{n}"] = png
        return {"ok": True, "logo": f"custom{n}"}

    def get(self, path, query):
        """GET of an API path, returns JSON-able data or raises KeyError"""
        if path == "/api/status":
            try:
                pc = int(query.get("pc", 0))
            except ValueError:
                pc = 0
            return self.status(pc if 0 <= pc < len(self.pcs) else 0)
        if path == "/api/log":
            return self.log
        if path == "/api/logos":
            return {"builtin": BUILTIN_LOGOS, "custom": sorted(self.custom), "image_bytes": LOGO_RAW,
                    "max_bytes": LOGO_MAX - 32, "ready": True}
        if path == "/api/templates":
            return TEMPLATES
        if path == "/api/wifi/networks":
            return NETWORKS
        raise KeyError(path)

    # ------------------------------------------------------------------ GRUB interface

    def find_pc(self, mac):
        mac = (mac or "").lower()
        for i, p in enumerate(self.pcs):
            if mac and p["mac"] == mac:
                return i
        if mac and 0 <= self.learning < len(self.pcs):
            i, self.learning = self.learning, -1
            self.pcs[i]["mac"] = mac
            self.note(self.tx(f"{self.pcs[i]['name']}: MAC {mac} gelernt", f"{self.pcs[i]['name']}: learned MAC {mac}"))
            return i
        return 0 if len(self.pcs) == 1 else -1

    def boot_cfg(self, mac):
        pc = self.find_pc(mac)
        p = self.pcs[pc if pc >= 0 else 0]
        os_ = self.next_os(p)
        if pc >= 0:
            from_queue = p["phase"] == "idle" and bool(p["queue"])
            p["fetched"], p["running"], p["grub_at"] = (os_, from_queue), None, self.now()
            if from_queue or p["phase"] != "idle":
                p["target"] = os_
                self.set_phase(p, "fetched")
        # part of the GRUB interface, unchanged since 0.9 so installed boot loaders keep working
        return f"# BootBox\nset bootbox_os={os_}\nset default={os_}\nset timeout={self.settings['grub_timeout_s']}\n"

    def booted(self, os_, mac):
        pc = self.find_pc(mac)
        if pc < 0 or os_ not in self.ids(self.pcs[pc]):
            return
        p = self.pcs[pc]
        if p["fetched"] and p["fetched"] == (os_, True) and p["queue"][:1] == [os_]:
            p["queue"].pop(0)
        p["fetched"], p["running"], p["target"], p["grub_at"], p["power"] = None, os_, os_, self.now(), "on"
        self.result(p, "started")
        self.set_phase(p, "idle")

    def grub_cfg(self, pc):
        """Short stand-in for the generated grub.cfg: the lines the tests read"""
        p = self.pcs[pc]
        lines = [f"# BootBox: grub.cfg for {p['name']} (mock)", f"set bootbox={self.box_ip or 'bootbox.local'}",
                 f"set default={p['default']}", "set timeout=5", ""]
        for s in p["systems"]:
            lines += [f'menuentry "{s["name"]}" --id {s["id"]} {{', f"    bootbox_melden {s['id']}", "}"]
        return "\n".join(lines) + "\n"

    def grub_boot(self, mac, os_=None):
        """Test helper: what GRUB does at a start (fetch the choice, report what it starts), over HTTP"""
        cfg = urllib.request.urlopen(f"{self.url}boot.cfg?mac={mac}", timeout=5).read().decode()
        chosen = os_ or next(z.split("=", 1)[1] for z in cfg.splitlines() if z.startswith("set bootbox_os="))
        urllib.request.urlopen(f"{self.url}gebootet/{chosen}?mac={mac}", timeout=5).read()
        return chosen

    # ------------------------------------------------------------------ server

    def start(self):
        box = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def send(self, data, ctype="application/json", code=200, headers=None):
                if not isinstance(data, bytes):
                    data = json.dumps(data, ensure_ascii=False).encode()
                    ctype = "application/json; charset=utf-8"
                self.send_response(code)
                self.send_header("Content-Type", ctype)
                self.send_header("Content-Length", str(len(data)))
                self.send_header("Cache-Control", "no-store")
                for k, v in (headers or {}).items():
                    self.send_header(k, v)
                self.end_headers()
                self.wfile.write(data)

            def file(self, path, ctype):
                return self.send(path.read_bytes(), ctype)

            def do_GET(self):
                path, _, q = self.path.partition("?")
                query = dict(x.partition("=")[::2] for x in q.split("&") if x)
                with box.lock:
                    box.requests.append(("GET " + path, None))
                    if path in LEGACY:
                        box.problem(f"GET {path}: 0.x path")
                        return self.send_error(404)
                    if path in ("/", "/index.html"):
                        page = "setup.html" if box.setup and not box.box_ip else "index.html"
                        return self.file(ROOT / "web" / page, "text/html; charset=utf-8")
                    if path == "/setup":
                        return self.file(ROOT / "web/setup.html", "text/html; charset=utf-8")
                    if path == "/worksans.woff2":
                        return self.file(ROOT / "assets/fonts/worksans.woff2", "font/woff2")
                    if path.startswith("/logo/") and path.endswith(".png"):
                        name = path[len("/logo/"):-4]
                        if name in box.custom:
                            return self.send(box.custom[name], "image/png")
                        png = ROOT / "firmware/generated/web-logos" / f"{name}.png"
                        svg = ROOT / "assets/os-logos" / f"{name}.svg"
                        if name in BUILTIN_LOGOS and png.is_file():
                            return self.file(png, "image/png")
                        if name in BUILTIN_LOGOS and svg.is_file():  # tools/generate.sh not run: the source logo
                            return self.file(svg, "image/svg+xml")
                        return self.send_error(404)
                    if path == "/boot.cfg":
                        return self.send(box.boot_cfg(query.get("mac", "")).encode(), "text/plain")
                    if path.startswith("/gebootet/"):
                        box.booted(path[len("/gebootet/"):], query.get("mac", ""))
                        return self.send(b"# ok\n", "text/plain")
                    if path == "/grub.cfg":
                        pc = int(query.get("pc", 0)) if query.get("pc", "0").isdigit() else 0
                        return self.send(box.grub_cfg(pc if pc < len(box.pcs) else 0).encode(),
                                         "text/plain; charset=utf-8",
                                         headers={"Content-Disposition": 'attachment; filename="grub.cfg"'})
                    try:
                        return self.send(box.get(path, query))
                    except KeyError:
                        pass
                    if box.setup:  # captive portal: every other address leads to the assistant
                        self.send_response(302)
                        self.send_header("Location", "/setup")
                        self.send_header("Content-Length", "0")
                        self.end_headers()
                        return
                    return self.send_error(404)

            def do_POST(self):
                path = self.path.partition("?")[0]
                raw = self.rfile.read(int(self.headers.get("Content-Length", 0)))
                with box.lock:
                    if path in LEGACY:
                        box.problem(f"POST {path}: 0.x path")
                        box.requests.append((path, None))
                        return self.send_error(404)
                    j = None
                    if path not in ("/api/logo", "/api/ota"):
                        try:
                            j = json.loads(raw or b"{}")
                        except ValueError:
                            box.problem(f"POST {path}: no JSON")
                            return self.send({"ok": False, "error": "JSON expected"}, code=400)
                    box.requests.append((path, j if j is not None else len(raw)))
                    try:
                        return self.send(box.post(path, j, raw))
                    except Problem as e:
                        return self.send({"ok": False, "error": str(e)}, code=400)
                    except KeyError:
                        box.problem(f"POST {path}: unknown path")
                        return self.send_error(404)

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.url = f"http://127.0.0.1:{self.server.server_address[1]}/"
        return self

    def stop(self):
        if self.server:
            self.server.shutdown()

    def sent(self, path):
        """JSON bodies sent to a POST path, without "pc" """
        with self.lock:
            return [{k: v for k, v in j.items() if k != "pc"} for p, j in self.requests
                    if p == path and isinstance(j, dict)]

    def sent_with_pc(self, path):
        with self.lock:
            return [j for p, j in self.requests if p == path and isinstance(j, dict)]


if __name__ == "__main__":
    # Run the mock on its own, e.g. to look at the web UI in a browser: python3 tests/web/mock_box.py [--setup]
    import sys
    b = MockBox(setup="--setup" in sys.argv).start()
    b.add_pc("Test-VM", mac="aa:bb:cc:dd:ee:02", ip="192.168.1.21", hidden=True) if "--setup" not in sys.argv else None
    print("mock box at", b.url, flush=True)
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        b.stop()
