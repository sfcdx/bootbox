<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Install

## 1. Flash the firmware

**In the browser (recommended):** Open the web flasher (link in the release and in the README), connect the board
by USB, "Install on the BootBox", choose the port (usually "USB JTAG/serial debug unit"). With a new board, tick
"Erase device". Works with Chrome or Edge on a computer, not on a phone and not with Firefox or Safari.

**With esptool:** Download `bootbox-<version>-factory.bin` from the
[release](https://github.com/sfcdx/bootbox/releases) and run

    esptool.py --chip esp32c6 write_flash 0x0 bootbox-<version>-factory.bin

The factory image also wipes the settings area. If you want to keep the settings, write the four parts
separately (this is what the web flasher does; the parts are in `dist/` of your own build or on the web flasher
page under `firmware/`):

    esptool.py --chip esp32c6 write_flash 0x0 bootloader.bin 0x8000 partition-table.bin \
        0xf000 ota_data_initial.bin 0x20000 bootbox.bin

If the board does not enter flash mode: hold BOOT, press RESET briefly, release BOOT.

**Build it yourself:** see [Build from source](../../README.md#build-from-source) in the README.

## 2. Set up with your phone

A fresh box opens the access point `BootBox-XXXX` and shows a QR code.

1. Scan the QR code with your phone (or choose `BootBox-XXXX` in the Wi-Fi menu). The setup assistant opens
   by itself; if not, open `http://192.168.4.1` in the browser.
2. Choose the **language**.
3. **Wi-Fi**: your network from the list, password. The box then shows its address in your home network.
4. **PC**: name, MAC address of the network card (for Wake-on-LAN) and optionally the IP. Do not have the MAC at
   hand? "Learn MAC": the box takes the MAC of the first PC whose GRUB asks it.
5. **Systems**: tap up to 6, in the order in which they should appear on the box. The first one is the
   default (power button).
6. **GRUB**: download `grub.cfg` and set up GRUB ([grub.md](grub.md)). Then start the PC once; the assistant
   shows as soon as GRUB reaches the box.
7. **Done**: The access point goes off. Connect the phone to your Wi-Fi again and open the box at its
   address.

It also works without a phone, on the device: gear icon, "Set up Wi-Fi", "Type it here". You then set up the PC
and systems in the web interface. You can start the assistant again later from the web interface ("Run setup again")
or on the device ("Set up Wi-Fi").

## 3. Updates

Web interface, "Network and firmware", choose the file `bootbox-<version>-ota.bin`, "Install". The box restarts
and keeps all settings. If the new firmware has no Wi-Fi after 60 seconds, the old one starts again. By
script: `curl -X POST --data-binary @bootbox-<version>-ota.bin http://<box>/api/ota`.

## Reset

`curl -X POST http://<box>/api/factory-reset` erases Wi-Fi, PCs and settings; the box starts in the
assistant.
