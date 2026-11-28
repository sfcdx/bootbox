<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Hardware and where to get it

## The box

| Part | Recommendation | Note |
|---|---|---|
| Board | Waveshare **ESP32-C6-Touch-LCD-1.47** (ESP32-C6, 8 MB flash, 1.47-inch display 172 x 320 with touch, microSD) | From Waveshare or the usual retailers, around 15 to 20 euros. Without display: [headless.md](headless.md). Other boards: [other-board.md](other-board.md) |
| Power supply | USB-C power supply, 5 V, 1 A is enough | Do not plug it into the PC: when the PC is off, the box still needs power |
| microSD | optional, FAT32 | The box writes its log when a card is inserted |
| Stand | optional | [BootBox Stand](stand.md) to print, about 24 g PLA, no supports |

The Wi-Fi of the ESP32-C6 only supports 2.4 GHz. So your Wi-Fi must have a 2.4 GHz band (most routers broadcast
both bands under one name).

## What the PC needs to support

- **UEFI** (not plain BIOS/CSM). GRUB runs as an EFI program.
- **Wired network.** GRUB cannot do Wi-Fi. The PC must be connected by LAN to the same network as the box.
- **Network stack in the UEFI** on ("Network Stack", "IPv4 PXE Support" or similar). Otherwise GRUB does not find
  a network card. You do not need the PXE boot itself; some firmware only connects the network card if it is in
  the boot order, though. In that case put the network option after the hard drive.
- **Wake-on-LAN** from the powered-off state (S5), if the box is supposed to switch the PC on. See
  [wake-on-lan.md](wake-on-lan.md). Without Wake-on-LAN everything else still works: you press the button, GRUB
  asks the box.
- For Secure Boot see [grub.md](grub.md#secure-boot).

## On the network

- The box needs a **fixed address**, because it is written into the `grub.cfg`: create a DHCP reservation in the
  router for the MAC of the box (shown in the web interface under "Network and firmware").
- The PC should also have a fixed address, so that the box can see whether it is running (optional).
