<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# BootBox without a display (headless)

The BootBox does not need its display to work: GRUB asks the box over HTTP, the box wakes the PC with Wake-on-LAN,
and you choose through the web interface, the [API](api.md), [MCP](mcp.md) or [Home Assistant](home-assistant.md).
For that there is a separate firmware variant without a display. It runs on a plain ESP32-C6 board for a few euros.

## Board

Recommended: **Espressif ESP32-C6-DevKitC-1-N8** (ESP32-C6, 8 MB flash). The variant uses:

| Part | Pin | Purpose |
|---|---|---|
| BOOT button | GPIO 9 | hold for 3 seconds: access point for setup on |
| RGB LED (WS2812) | GPIO 8 | state of the box, see below |

Other ESP32-C6 boards work too if they have 8 MB of flash (the partition table is the same as on the box with a
display). If the button or LED sit on other pins, change them under "BootBox" in `idf.py menuconfig` when you build
it yourself: `CONFIG_BOOTBOX_BUTTON_GPIO` (default 9, -1 = no button), `CONFIG_BOOTBOX_LED` and
`CONFIG_BOOTBOX_LED_GPIO` (default 8), `CONFIG_BOOTBOX_AP_NO_WIFI_S` (access point after this many seconds without
Wi-Fi, default 120, 0 = never). A board without an LED works just the same, it simply shows nothing. With 4 MB of flash: see
[other-board.md](other-board.md).

## Installing the firmware

**In the browser (recommended):** Open the web flasher (link in the release and in the README), pick **"Without
display"**, connect the board over USB, "Install on the BootBox", pick the port. On the DevKitC either USB socket
works; on the socket labelled "USB" the port is usually called "USB JTAG/serial debug unit". For a new board tick
"Erase device".

**With esptool:** Download `bootbox-<version>-headless-factory.bin` from the
[release](https://github.com/sfcdx/bootbox/releases) and run

    esptool.py --chip esp32c6 write_flash 0x0 bootbox-<version>-headless-factory.bin

The factory image also clears the settings area. If the board does not enter flash mode: hold BOOT, press RESET
briefly, release BOOT.

**Updates** work through the web interface as on the box with a display (Network and firmware), but always with the
file of your variant: `bootbox-<version>-headless-ota.bin`. The file without "headless" is for the display board.

**Build it yourself:** `bash tools/build.sh firmware headless` (Docker only), result in `dist/headless/`. The
variant is made from `firmware/sdkconfig.defaults` and `firmware/sdkconfig.headless` (`CONFIG_BOOTBOX_DISPLAY=n`).

## Setup

A fresh box opens the access point `BootBox-XXXX` (the last four digits of its MAC address). Without a display there
is no QR code:

1. Open the Wi-Fi menu on your phone and pick `BootBox-XXXX` (open network, no password).
2. The setup assistant opens by itself. If not, open `http://192.168.4.1` in the browser.
3. Continue as with the display box: language, Wi-Fi, PC, systems, GRUB, done
   ([install.md](install.md#2-set-up-with-your-phone)).

Afterwards the box is reachable in your home network at the address the assistant shows, usually also at
`http://bootbox.local`.

## What the LED shows

| LED | Meaning |
|---|---|
| off | on Wi-Fi, all fine |
| blinking yellow | access point `BootBox-XXXX` is on (setup) |
| dim red | no Wi-Fi |
| blinking blue | the box is waking a PC |

## Opening the access point again without a display

New Wi-Fi, new password or a new router:

- **Hold the BOOT button for 3 seconds.** The access point comes on, the settings stay. Then set up as above.
- **By itself:** If the box cannot find its Wi-Fi for 2 minutes (`CONFIG_BOOTBOX_AP_NO_WIFI_S`), it opens the access point on its own. Once the Wi-Fi
  is back and nobody is connected to the access point any more, it switches it off again after 30 seconds.
- In the web interface: "Run setup again".

## Reset

- **Over the network:** `curl -X POST http://bootbox.local/api/factory-reset` deletes all settings including Wi-Fi.
  The box restarts and opens the access point like a fresh box.
- **Over USB:** flash again in the web flasher with "Erase device", or

      esptool.py --chip esp32c6 erase_flash

  and then install the firmware again.

## Limits

- Nothing can be chosen on the device itself. You choose the system in the web interface, over the API, MCP or Home
  Assistant; without a choice GRUB starts the default system as always.
- No log on microSD. The log lives in RAM (`/api/log`, web interface) and is empty after a restart.
- What only makes sense with a display is missing: screen capture (`/api/screen`) and virtual taps
  (`/api/debug/tap`) answer with 404. The web interface hides the settings for screensaver and brightness.
  `/api/status` contains `"display": false`.
- Custom logos can still be uploaded; they show up in the web interface.
- The variant is built with every release but has not been tried on a real DevKitC yet. Feedback is welcome.
