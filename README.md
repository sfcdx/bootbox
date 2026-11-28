<!-- SPDX-FileCopyrightText: 2026 Trap5 -->
<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
<p align="center">
  <img src="docs/images/banner.svg" alt="BootBox: tap an OS on a tiny touch screen, your PC wakes up and boots exactly that" width="100%">
</p>

<p align="center">
  <a href="LICENSE"><img alt="Firmware: GPL-3.0-or-later" src="https://img.shields.io/badge/firmware-GPL--3.0--or--later-D9C07E?style=flat-square&labelColor=121212"></a>
  <a href="LICENSES/CERN-OHL-S-2.0.txt"><img alt="Hardware: CERN-OHL-S-2.0" src="https://img.shields.io/badge/stand-CERN--OHL--S--2.0-D9C07E?style=flat-square&labelColor=121212"></a>
  <img alt="ESP32-C6" src="https://img.shields.io/badge/chip-ESP32--C6-F2EEE6?style=flat-square&labelColor=121212">
  <img alt="ESP-IDF 5.5" src="https://img.shields.io/badge/ESP--IDF-5.5-F2EEE6?style=flat-square&labelColor=121212">
  <img alt="LVGL 9" src="https://img.shields.io/badge/LVGL-9-F2EEE6?style=flat-square&labelColor=121212">
  <img alt="REUSE compliant" src="https://img.shields.io/badge/REUSE-compliant-F2EEE6?style=flat-square&labelColor=121212">
</p>

<p align="center">
  <a href="#quick-start"><b>Quick start</b></a> ·
  <a href="#hardware"><b>Hardware</b></a> ·
  <a href="#install-by-hand"><b>Install by hand</b></a> ·
  <a href="docs/en/README.md"><b>Guides</b></a> ·
  <a href="https://www.trap5.de/en/projects/bootbox/"><b>Project page</b></a>
</p>

---

**BootBox** is a small Wi-Fi gadget that sits on your desk and decides which operating system your PC boots.
Tap *Windows*, *Fedora* or *Bazzite* on its touch screen: the box wakes the PC with Wake-on-LAN, and a tiny
GRUB on the PC asks the box over HTTP what to start. No more babysitting the boot menu, no more "oops, it booted
Windows again". If the box is off or unreachable, the PC simply starts its default system.

<p align="center"><img src="docs/images/hero-en.png" alt="BootBox on its desk stand, showing Windows, Omarchy and Bazzite" width="720"></p>

## Why

Dual- and triple-boot machines are great until you have to sit in front of them at exactly the right second.
BootBox turns the boot choice into something you can do from the couch, from your phone, from a script or from
an AI assistant, and before the PC is even on.

## Features

- **One tap boots.** Tap a system while the PC is off: short countdown, Wake-on-LAN, the PC boots that system.
- **Queue.** Plan the next starts ("next reboot Linux, after that Windows"). Every start of the PC takes
  position 1, no matter whether it came from the power button, a reboot or someone else's Wake-on-LAN.
- **Safe fallback.** Box off, Wi-Fi gone? GRUB waits about 5 seconds, then boots the default system.
- **Up to 4 PCs with 6 systems each,** with built-in logos for Windows, Ubuntu, Fedora, Bazzite, Debian, Mint,
  Pop!_OS, openSUSE, NixOS, Manjaro, EndeavourOS, CachyOS, Omarchy and more, or upload your own.
- **Polished boot screen.** The BootBox GRUB shows a clean splash with the logo, and a tile menu only if you
  hold a key or the box does not answer. At power-on the box itself plays a short logo animation, the same one
  as in the banner above.
- **Web interface, HTTP API and MCP server** built in: control it from the browser, from Home Assistant, from
  shell scripts or let an AI assistant boot the right OS for a job.
- **Setup with your phone.** Flash in the browser, scan the QR code, done. No app, no cloud, no account.
- **Over-the-air updates** with automatic rollback.
- **Works with or without a display.** The touch display is the nice way; a bare ESP32-C6 board works too.
- **Printable desk stand.** The *BootBox Stand* holds the display at 30 degrees and hides the cable.

## How it works

```mermaid
sequenceDiagram
    autonumber
    actor You
    participant BB as BootBox (ESP32-C6)
    participant PC as PC (UEFI)
    participant GRUB as BootBox GRUB
    You->>BB: tap "Fedora"
    BB->>PC: Wake-on-LAN magic packet
    PC->>GRUB: UEFI starts BootBox GRUB first
    GRUB->>BB: GET /boot.cfg (HTTP, wired LAN)
    BB-->>GRUB: "Fedora"
    GRUB->>PC: chainload Fedora's own bootloader (shim)
    BB-->>You: "Fedora is starting"
```

The existing bootloaders stay untouched. BootBox GRUB sits first in the UEFI boot order and only hands over to
the Windows Boot Manager, shim, systemd-boot or Limine that are already on your disks.

## Screens

| Home | Countdown | Queue | Several PCs | Screensaver |
|:---:|:---:|:---:|:---:|:---:|
| <img src="docs/images/screen-home-en.png" alt="Home screen with three systems" width="150"> | <img src="docs/images/screen-countdown-en.png" alt="Countdown before the PC wakes" width="150"> | <img src="docs/images/screen-queue-en.png" alt="Queue of the next starts" width="150"> | <img src="docs/images/screen-pcs-en.png" alt="List of several PCs" width="150"> | <img src="docs/images/screen-screensaver-en.png" alt="Dimmed screensaver with the BootBox logo" width="150"> |

On the PC, BootBox GRUB shows only the logo while the chosen system starts. Hold a key, or let the box be
unreachable, and you get the tile menu:

| Splash (normal case) | Menu after a key press |
|:---:|:---:|
| <img src="docs/images/grub-splash.png" alt="BootBox GRUB splash: only the logo on black" width="420"> | <img src="docs/images/grub-menu-en.png" alt="BootBox GRUB tile menu" width="420"> |

All display screenshots come straight from the firmware's headless simulator (`tools/sim/`), so they always match
the code.

## Hardware

### Option A: with touch display (recommended)

| Part | What | Price (approx.) |
|---|---|---|
| Board | [Waveshare **ESP32-C6-Touch-LCD-1.47**](https://www.waveshare.com/esp32-c6-touch-lcd-1.47.htm): ESP32-C6, 8 MB flash, 1.47" IPS 172 x 320 with capacitive touch, microSD slot | 15 to 20 EUR |
| Power | any USB-C power supply, 5 V / 1 A | |
| Stand | *BootBox Stand*, 3D printed, about 24 g PLA, no supports, see [BootBox Stand](docs/en/stand.md) | < 1 EUR |
| microSD | optional, FAT32, the box writes its log there | |

### Option B: without display (headless)

| Part | What | Price (approx.) |
|---|---|---|
| Board | any **ESP32-C6 board with 8 MB flash**, tested target: Espressif **ESP32-C6-DevKitC-1-N8** | 8 to 12 EUR |
| Power | any USB power supply | |

Same firmware features, controlled through the web interface, API, MCP or Home Assistant. On the DevKitC the
RGB LED shows the state (blue: waking, yellow: setup hotspot, red: no Wi-Fi) and holding **BOOT** for 3 seconds
opens the setup hotspot. Details:
[docs/en/headless.md](docs/en/headless.md).

### What your PC needs

| Requirement | Why |
|---|---|
| **UEFI** (no legacy BIOS/CSM) | BootBox GRUB is an EFI program |
| **Wired Ethernet** in the same network as the box | GRUB has no Wi-Fi |
| **UEFI network stack** enabled | so GRUB can find the network card |
| **Wake-on-LAN from S5** (optional) | so the box can switch the PC on; without it, press the power button and GRUB still asks the box |
| Secure Boot: off, or sign BootBox GRUB yourself | see [GRUB guide](docs/en/grub.md#secure-boot) |

### What your network needs

- **2.4 GHz Wi-Fi** (the ESP32-C6 has no 5 GHz). Most routers send both bands under one name.
- A **fixed IP for the box** (DHCP reservation in your router), because it is written into the `grub.cfg`.

## Quick start

1. **Flash** the firmware in Chrome or Edge with the [web flasher](https://sfcdx.github.io/bootbox/): plug the
   board in via USB, click *Install*, pick the variant (with display / without display).
2. **Set up with your phone:** the box opens the hotspot `BootBox-XXXX` and shows a QR code. Scan it, choose
   language, Wi-Fi, your PC (name, MAC) and up to 6 systems.
3. **Enable Wake-on-LAN** on the PC (BIOS and OS): [docs/en/wake-on-lan.md](docs/en/wake-on-lan.md).
4. **Install BootBox GRUB** on the PC's EFI partition with the `grub.cfg` your box generates:
   [docs/en/grub.md](docs/en/grub.md).
5. **Tap a system.** That's it.

## Install by hand

Everything the web flasher does also works without it.

### Flash with esptool

Download `bootbox-<version>-factory.bin` (display variant) or `bootbox-<version>-headless-factory.bin` from the
[releases](https://github.com/sfcdx/bootbox/releases) and write it in one go:

```sh
pip install esptool
esptool.py --chip esp32c6 write_flash 0x0 bootbox-<version>-factory.bin
```

You can check the download against `SHA256SUMS` from the same release (`sha256sum -c SHA256SUMS --ignore-missing`).
The factory image also clears the settings. To keep them, write the four parts separately, as the web flasher
does. The parts are in `dist/` of your own build (see below) or on the web flasher page under `firmware/`
(`firmware/headless/` for the variant without display):

```sh
esptool.py --chip esp32c6 write_flash 0x0 bootloader.bin 0x8000 partition-table.bin \
    0xf000 ota_data_initial.bin 0x20000 bootbox.bin
```

Board does not enter flash mode? Hold **BOOT**, tap **RESET**, release **BOOT**.

### Build from source

You only need Docker. `tools/build.sh` builds the container images it needs and runs every step inside them.

```sh
git clone https://github.com/sfcdx/bootbox && cd bootbox
bash tools/build.sh firmware            # firmware with display -> dist/
bash tools/build.sh firmware headless   # firmware without display -> dist/headless/ (or: all)
bash tools/build.sh sim                 # simulator screenshots -> build/sim/images/
bash tools/build.sh grub                # BootBox GRUB with theme -> build/grub/BOOTX64.EFI
bash tools/build.sh release 1.0.0       # both variants as release files -> release/
```

Fonts and logos for the firmware are not kept in Git. The firmware, simulator and release steps generate them
into `firmware/generated/` first (`bash tools/build.sh generate` does only that). The firmware by hand:

```sh
docker build -t bootbox-tools:3 tools
docker run --rm -v "$PWD:/w" -w /w bootbox-tools:3 sh tools/generate.sh
docker run --rm -v "$PWD:/w" -w /w espressif/idf:v5.5.6 bash tools/build-firmware.sh standard
```

The core tests are plain C and need only gcc: `bash tools/ci-core.sh`, or inside the tools image with
`docker run --rm -v "$PWD:/w" -w /w bootbox-tools:3 bash tools/ci-core.sh`.

Then flash `dist/` with esptool as above, or update a running box over the air:

```sh
curl -X POST --data-binary @dist/bootbox.bin http://<box>/api/ota
```

### Set up GRUB by hand (Linux)

```sh
sudo mkdir -p /boot/efi/EFI/bootbox
sudo cp bootbox-grub-x64.efi /boot/efi/EFI/bootbox/BOOTX64.EFI
curl -o grub.cfg "http://<box>/grub.cfg?pc=0" && sudo cp grub.cfg /boot/efi/EFI/bootbox/grub.cfg
sudo efibootmgr -c -d /dev/nvme0n1 -p 1 -L BootBox -l '\EFI\bootbox\BOOTX64.EFI'   # disk and ESP: see lsblk
```

Then move the *BootBox* entry to the front with `efibootmgr -o`. Windows-only machines, several Linux installs,
Secure Boot and how to undo everything: [docs/en/grub.md](docs/en/grub.md).

## Control it from anywhere

```sh
curl http://<box>/api/status                                       # PCs, systems, queue
curl -X POST http://<box>/api/start -d '{"pc":0,"os":"fedora"}'    # wake the first PC into Fedora
curl -X POST http://<box>/api/queue -d '{"queue":["fedora","windows"]}'  # plan the next two starts
```

- [HTTP API](docs/en/api.md)
- [MCP server](docs/en/mcp.md) for Claude and other AI assistants (`http://<box>/mcp`)
- [Home Assistant](docs/en/home-assistant.md): buttons and sensors

## BootBox Stand

A one-piece desk stand for the Waveshare board, printed standing, no supports, no brim. A flat base like a small
desktop computer, the display tilted back by 30 degrees, the USB-C cable runs through a channel under the base.
STL and STEP in [`hardware/stand/`](hardware/stand/), print settings in [docs/en/stand.md](docs/en/stand.md).

<p align="center">
  <img src="docs/images/stand-logo.png" alt="BootBox Stand: logo embossed below the display" width="260">
  <img src="docs/images/stand-side.png" alt="BootBox Stand from the side, display tilted back by 30 degrees" width="260">
  <img src="docs/images/stand-back.png" alt="BootBox Stand from behind with the cable channel" width="260">
</p>

## Built on

| Part | Project |
|---|---|
| Firmware | [ESP-IDF 5.5](https://github.com/espressif/esp-idf) (Apache-2.0) |
| User interface | [LVGL 9](https://lvgl.io) (MIT), font [Work Sans](https://github.com/weiweihuanghuang/Work-Sans) (OFL-1.1) |
| Display and touch drivers | JD9853 and AXS5106 from Waveshare/Espressif (Apache-2.0) |
| Boot side | [GNU GRUB 2.12](https://www.gnu.org/software/grub/) with a shorter network retry schedule and a theme, built in `grub/builder/` |
| Web flasher | [ESP Web Tools](https://esphome.github.io/esp-web-tools/) |
| AI integration | [Model Context Protocol](https://modelcontextprotocol.io) (streamable HTTP) |

## Repository layout

| Folder | Content |
|---|---|
| [`firmware/`](firmware/) | ESP-IDF project: `components/core` (rules, queue, GRUB answers; plain C, runs on your PC too), `components/ui` (LVGL 9 screens), `main` (display, Wi-Fi, HTTP, MCP, OTA); `generated/` is created by the build |
| [`web/`](web/) | web interface (`index.html`) and setup assistant (`setup.html`), embedded into the firmware; `flasher/` is the web flasher page (ESP Web Tools) for GitHub Pages |
| [`grub/`](grub/) | `grub.cfg` example, GRUB build with patch (`builder/`), boot theme (`theme/`) |
| [`hardware/stand/`](hardware/stand/) | BootBox Stand: STL and STEP for 3D printing, product images |
| [`tools/`](tools/) | build, release, fonts, logos; `sim/` is the headless simulator that renders every screen to PNG |
| [`tests/`](tests/) | core tests and browser tests |
| [`assets/`](assets/) | BootBox logo (`brand/`), font (`fonts/`), OS logos with origin and licence notes (`os-logos/`) |
| [`docs/`](docs/en/README.md) | guides (`en/`) and images (`images/`) |

## Security

BootBox has no login. It belongs in your home network and never on the internet (no port forwarding). Anyone in
the same network can use it. The setup hotspot is open and switches off once setup is done.

## Licence

Copyright (C) 2026 [Trap5](https://trap5.de).

- Firmware, web interface, GRUB part and tools: **GPL-3.0-or-later** ([LICENSE](LICENSE))
- BootBox Stand (CAD files): **CERN-OHL-S-2.0** ([LICENSES/CERN-OHL-S-2.0.txt](LICENSES/CERN-OHL-S-2.0.txt))
- Documentation and images: **CC BY-SA 4.0**
- Third-party parts keep their licence (drivers and ESP-IDF Apache-2.0, LVGL MIT, Work Sans OFL-1.1). OS logos
  are trademarks of their owners and are included only to label the systems
  ([assets/os-logos/ORIGIN.md](assets/os-logos/ORIGIN.md)).

The repository is [REUSE](https://reuse.software) compliant.

## Contributing

Issues and pull requests are welcome. Before a pull request, run the core tests and build the firmware
(`bash tools/ci-core.sh`, `bash tools/build.sh firmware all`); changes to the display should come with simulator
screenshots (`bash tools/build.sh sim`). Details and the sign-off rule: [CONTRIBUTING.md](CONTRIBUTING.md).

---

<p align="center">Made by <a href="https://www.trap5.de/en/"><b>Trap5</b></a> · <a href="https://www.trap5.de/en/projects/bootbox/">BootBox at trap5.de</a></p>
