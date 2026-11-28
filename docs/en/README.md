<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# BootBox: Guides

The BootBox is a small device with a touch display on your Wi-Fi. You tap an operating system, the box wakes
your PC with Wake-on-LAN, and when it starts, GRUB asks the box over HTTP what to boot. If the box cannot be
reached, the default system starts. Up to 4 PCs with up to 6 systems each, one queue per PC, web interface,
HTTP API and MCP server for AI assistants.

## The way to a running box

1. [Hardware and where to get it](hardware.md): board, power supply, what the PC needs to support.
   Without display: [headless.md](headless.md). Desk stand to print: [BootBox Stand](stand.md).
2. [Install](install.md): flash the firmware in the browser, set up with your phone.
3. [Wake-on-LAN](wake-on-lan.md): BIOS, Windows, Linux.
4. [Set up GRUB](grub.md): GRUB as the first bootloader, Windows and Linux, several Linux systems, Secure Boot,
   fallback without the box.

## More

- [Systems and logos](systems-and-logos.md): your own systems, boot files, your own logos.
- [HTTP API](api.md) and [MCP server](mcp.md): control the box from scripts and AI assistants.
- [Home Assistant](home-assistant.md): buttons and sensors.
- [Another board or display](other-board.md): what to adjust when you port it.

## How the choice works

- **Every start takes position 1 of the queue**, whether it is the power button, a restart or Wake-on-LAN from
  anyone. If the queue is empty, the default system starts.
- **Tapping a system**: If the PC is off, the box wakes it after a short countdown for exactly this system;
  the queue stays untouched. If the PC is running, the system goes to position 1 (the box cannot restart a
  running PC).
- **The box never wakes on its own.** Position 1 is only dropped once GRUB reports the start.
- **Without the box** (off, Wi-Fi gone) GRUB waits about 5 seconds and then starts the default system.
- **At rest** the display shows a dimmed screensaver with the BootBox logo after one minute; 20 seconds later the
  display goes dark. A tap opens the start page of the first PC. Adjustable in the web interface (dimmed, brighter,
  display off; display off after 20 s, 1 min or never).
- **Test PCs** can be hidden on the display (web interface, "PC and GRUB"). They keep working through GRUB, API and
  MCP but do not appear on the display.

## Security

The box has no login. It belongs in your own home network and never on the internet (no port forwarding). Anyone
on the same network can operate it. The access point during setup is open and goes off afterwards.
