<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# HTTP API

Port 80, JSON, no login (home network only). Calls that concern a PC take `"pc": <number>` in the JSON or
`?pc=<number>` in the address; without it the first PC (number 0) applies. Systems are addressed by their ID
(e.g. `"windows"`). Errors: status 400 with `{"ok":false,"error":"..."}`.

## Read

| Call | Response |
|---|---|
| `GET /api/status?pc=0` | `box` (version, address, Wi-Fi, setup, touches, `display`: false without a display), `pcs` (short overview of all PCs), `state` (state of the chosen PC), `systems` (its system table) |
| `GET /api/log` | log, newest entry first (`time`, `text`) |
| `GET /api/templates` | built-in system templates |
| `GET /api/logos` | `builtin` and `custom` (uploaded) logo ids, `image_bytes`, `max_bytes` (size limit of one upload), `ready` |
| `GET /logo/<name>.png` | logo as PNG (88 px) |
| `GET /grub.cfg?pc=0` | ready-made `grub.cfg` for this PC |
| `GET /api/wifi/networks` | visible Wi-Fi networks (`ssid`, `rssi`) |
| `GET /api/screen` | capture of the display as BMP (404 without a display) |

The shape of `/api/status`:

    {"box":    {"version", "ip", "wifi", "rssi", "clock", "sd", "setup", "uptime_s", "ap", "display",
                "screensaver", "touches": {"n", "x", "y", "ago_s"}},
     "pcs":    [{"pc", "name", "mac", "ip", "power", "phase", "running", "next", "learning", "hidden"}],
     "state":  {"pc", "name", "status", "phase", "target", "countdown", "power", "running", "next", "default",
                "result", "result_seq", "grub_ago_s", "queue": [...], "settings": {...}, "hidden"},
     "systems": [{"id", "name", "logo", "color", "efi"}]}

Important fields in `state`:

| Field | Meaning |
|---|---|
| `power` | `on`, `off` or `unknown` (needs the IP of the PC) |
| `phase` | `idle`, `countdown`, `waking`, `fetched` (GRUB has fetched the choice) |
| `running` | ID of the running system, or `null` |
| `next` | what the next start gets |
| `queue` | the planned starts, position 1 first |
| `default` | default system of this PC |
| `result` | outcome of the last run: `none`, `started`, `cancelled`, `no_answer` |
| `grub_ago_s` | seconds since the last message from GRUB, `null` if GRUB has not been in touch yet |

## Operate

| Call | Effect |
|---|---|
| `POST /api/start {"os":"bazzite","immediate":false}` | PC off: countdown (without `immediate` or with `false`; `true` wakes at once) and wake, response `{"ok":true,"result":"countdown"}`. PC on: the system goes to position 1, `"result":"queued"`. Other results: `busy`, `invalid`, `full` |
| `POST /api/cancel` | cancel the countdown |
| `POST /api/queue {"queue":["omarchy","bazzite"]}` | replace the queue (at most 8) |
| `POST /api/queue/insert {"os":"windows","position":1}` | insert, without `position` at the end; error when the queue is full |

## Configure

| Call | Effect |
|---|---|
| `POST /api/settings {...}` | `default` (per PC), `brightness` (5 to 100), `screensaver_s` (screensaver after, 0 = never), `screensaver_brightness` (0 = display off), `screen_off_s` (display off this long after the screensaver appeared, default 20, 0 = never), `countdown_s` (default 2), `grub_timeout_s` (seconds for a key under the splash, default 1, 0 = at once), `language` (`de`, `en`) |
| `POST /api/systems {"systems":[...],"default":"windows"}` | replace the system table, fields as in `/api/templates` (`id`, `name`, `logo`, `color`, `efi`) |
| `POST /api/pcs/update {"name":"..","mac":"..","ip":".."}` | name the PC, set MAC and IP (an empty MAC deletes it); `"hidden":true` hides a test PC on the display (the last visible one stays) |
| `POST /api/pcs/add {"name":"Workbench"}` | add a PC (at most 4), response `{"ok":true,"pc":1}`; with `"hidden":true` it starts hidden |
| `POST /api/pcs/remove {"pc":1}` | remove a PC |
| `POST /api/pcs/learn {"pc":1}` | the next unknown GRUB gives its MAC to this PC; `-1` ends learning |
| `POST /api/logo` | custom logo: images of 20, 44 and 56 px as RGB565A8, followed by a PNG; response `{"ok":true,"logo":"custom3"}` |
| `POST /api/wifi {"ssid":"..","password":".."}` | change Wi-Fi |
| `POST /api/ota` | firmware update (the `-ota.bin` file as raw data) |
| `POST /api/restart`, `POST /api/factory-reset` | restart, factory state |
| `POST /api/setup/start`, `POST /api/setup/done` | access point for the setup assistant on and off |

## For GRUB

These paths are part of the boot interface and stay as they are, so installed boot loaders keep working.

| Call | Purpose |
|---|---|
| `GET /boot.cfg?mac=..` | GRUB fetches the choice (`set default=...`). The box recognises the PC by the MAC (parameter or its ARP table) or by the IP |
| `GET /gebootet/<id>?mac=..` | GRUB reports what it starts; only this uses up position 1 |

## Examples

    curl http://bootbox.local/api/status | jq .state.next
    curl -X POST -d '{"os":"windows","immediate":true}' http://bootbox.local/api/start
    curl -X POST -d '{"pc":1,"queue":["debian"]}' http://bootbox.local/api/queue

## Testing without the device

`POST /api/debug/tap {"x":80,"y":120,"ms":80}` taps the display virtually (with `x2`, `y2` to drag),
`POST /api/debug/fault {"kind":"silence","seconds":60}` simulates faults for tests (`kind`: `silence`, `slow`,
`error`, `off`).
