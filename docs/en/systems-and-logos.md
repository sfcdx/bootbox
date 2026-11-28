<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Systems and logos

## Systems

Web interface, section "Systems" (with several PCs, for the PC chosen at the top). Up to 6 systems per PC.

| Field | Meaning |
|---|---|
| Name | What is shown on the box, up to 23 characters |
| ID | Menu ID in GRUB and name in the API and MCP: lowercase letters, digits, `_` and `-`, up to 15 characters, unique per PC |
| Boot file | Path of the bootloader on the EFI partition, e.g. `/EFI/fedora/shimx64.efi`; only for the generated `grub.cfg` |
| Logo | built-in logo, a custom image or "Letter" (first letter on the system colour) |
| Colour | Background of the letter tile |

"Add" takes a template with the usual boot files: Windows, Ubuntu, Fedora, Debian, Arch Linux,
Linux Mint, Pop!_OS, openSUSE, Bazzite, SteamOS, Omarchy, NixOS, Manjaro, EndeavourOS, CachyOS, Linux. With the
arrows you change the order on the box. After "Save" the queue follows the IDs: a
renamed system stays in the queue, a removed one drops out.

**After every change to IDs or boot files, reload the `grub.cfg` and copy it to the ESP**
([grub.md](grub.md)). Name, logo and colour do not need this.

On the device: 1 to 3 systems as wide tiles, 4 flatter, 5 and 6 as a grid. You choose the default system (power
button) on the device under the gear icon or in the web interface.

## Custom logos

In the system editor choose "Custom image" (PNG, SVG or JPG, ideally square with a transparent margin). The
browser converts the image to the sizes of the box and sends it over; then "Save". The box has 24 slots
for custom logos. A slot becomes free when no system uses the logo any more.

## Built-in logos and trademarks

The built-in logos are trademarks of their owners and are not under the licence of the BootBox. Origin and
licence of each logo: [assets/os-logos/ORIGIN.md](../../assets/os-logos/ORIGIN.md). Arch Linux and SteamOS are not built in (licence or no source with
a clear origin); they appear as a letter, and you can upload the logo yourself. Your own builds can change the
list in `tools/gen-logos.sh`.
