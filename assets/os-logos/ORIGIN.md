<!-- SPDX-FileCopyrightText: 2026 Trap5 -->
<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Origin of the OS logos

The logos are taken unchanged from their source (project rule: never redraw, distort or recolour a trademark).
`tools/gen-logos.sh` only renders them to fixed sizes for LVGL and the web interface and, while doing so, only
trims empty border.

## Files

All entries as of 19.11.2026. SHA-256 of the file in this folder. Every file was checked before it was taken
over: real SVG, no `<script>`, no `foreignObject`, no embedded or external images, no external `href`/`url()`, no
event attributes, no external entities. Nothing had to be removed from any file.

| File | Source | Licence of the artwork | SHA-256 | share |
|---|---|---|---|---|
| `windows.svg` | Wikimedia Commons, `Windows_logo_-_2021.svg` (Windows logo by Microsoft, colour #0078D4) | public domain according to Commons (too simple for copyright) | `0f6b74d8d8ede1ec0e454b3c6fcdfba65fbe989af9a49ad4ff0c498f4dc3afbb` | 0.84 |
| `bazzite.svg` | ublue-os/bazzite, `press_kit/Bazzite_Color.svg` (official press kit), commit fbc91909 | Apache-2.0 (repository) | `55b4564dcb27eee4d1a8ce354a13d7c7af65dd36f9cd8da8b4f17f1bf47770ad` | 1.0 |
| `bazzite-bw.svg` | ublue-os/bazzite, `press_kit/Bazzite_BW.svg` | Apache-2.0 (repository) | `b8ed2eb5d5bd27386093b5043c66913d6c68cd3d8047ce680839f1b679990ef2` | |
| `omarchy.ttf` | basecamp/omarchy, `default/fonts/omarchy/omarchy.ttf`, glyph U+E900 = Omarchy logo (according to `default/fonts/omarchy/README.md`), commit d54cde78 | MIT (repository) | `8f111edf1667d109a1c746e8060b0e109cb931d8ea91cb94312e0b497cb9099e` | 0.92 |
| `ubuntu.svg` | Canonical, official downloads https://design.ubuntu.com/downloads, file https://assets.ubuntu.com/v1/82818827-CoF_white.svg (Circle of Friends, white version for dark backgrounds) | Canonical, no free licence stated; Commons rates the orange version as public domain (PD-textlogo) | `cd2ccc7b80b63c763630b7f7c1a91aaa03f1be434a36f697e967c30f7e73e8f5` | 0.92 |
| `fedora.svg` | Wikimedia Commons, `Fedora_icon_(2021).svg`, version of 23.06.2026; according to Commons vectorised and adapted from https://pagure.io/fedora-logos (`fedora/fedora_logo.svg`) | public domain according to Commons (PD-textlogo), trademark | `e0cad9aa4736a492cbeed7f875cb6a7ddfeab54879fc9e218fc00933ef18b6b6` | 0.88 |
| `debian.svg` | Debian, https://www.debian.org/logos/openlogo-nd.svg (Open Use Logo without the word mark) | LGPL-3.0-or-later or, at your option, CC BY-SA 3.0, Copyright (c) 1999 Software in the Public Interest, Inc. | `89a3ca1a1bc91610edcc637457e7275a159309f4621829b2a0170e28970cac20` | 0.92 |
| `mint.svg` | Wikimedia Commons, `Linux_Mint_logo_without_wordmark.svg`, version of 07.11.2021; according to Commons from the official logos on linuxmint-art.org | CC BY 3.0 according to Commons | `fa16d1a42f20f2f1f33240762b790f3e87e4a854ed40e0e5683c19ebc89cdd79` | 0.92 |
| `popos.svg` | Wikimedia Commons, `Pop!_OS_Icon.svg`, version of 29.06.2023; according to Commons from Pop!_OS 22.04 LTS, author System76 | public domain according to Commons (PD-textlogo), trademark | `7e97847445c33d88c3bfeed5e0451a594003c2634a6a83ac1bc45ed91a1cc651` | 0.92 |
| `opensuse.svg` | openSUSE/artwork, `logos/official/geeko-color.svg`, last change of the file in commit 4d961f17f5, fetched at 77e2c744e9 | CC BY-SA 3.0 (`README.md`/`LICENSE.md` of the repository) | `39687be6f8d7a91087db8035251e2533bfb5a711e91b8a7097f84a3dcff283ca` | 1.0 |
| `nixos.svg` | NixOS/nixos-artwork, `logo/nix-snowflake-white.svg` (white version, for dark backgrounds according to `logo/README.md`), last change in commit 56b7a57880, fetched at 9d2cdedd73 | CC BY 4.0 (`logo/README.md`), design by Simon Frankau, revised by Tim Cuthbertson | `27fb7de01cf47d408bf769b5258f60ce7bb40cb7f2eae2103ba00918adc21006` | 0.96 |
| `manjaro.svg` | Wikimedia Commons, `Manjaro-logo.svg`, version of 25.02.2024; according to Commons vectorised after https://gitlab.manjaro.org/artwork/branding/logo (`logo.svg`) | public domain according to Commons (PD-textlogo) | `0ed07caf873999266f4dddb62d8c149da22bb8e3afa0ee7fb713b02f2987ceb8` | 0.84 |
| `endeavouros.svg` | endeavouros-team/Branding, `EndeavourOS-logo-files/endeavouros.svg` (symbol only), last change in commit 9c64d8bc87, fetched at 8658d2e533 | GPL-3.0 (repository) | `8b69b1cfd399573fd1aa8d97019938c59d032e95b86100e24a516086a26bfe5a` | 1.0 |
| `cachyos.svg` | Wikimedia Commons, `CachyOS_Logo.svg`, version of 30.01.2023; uploaded by ptr1337 (CachyOS developer), source cachyos.org | GPL according to Commons | `5dd65b4e486293971c1a9b4560670085c887b02720c13740e55c585594b0393c` | 0.92 |
| `linux.svg` | Wikimedia Commons, `Tux.svg` (Tux, generic Linux), version of 27.04.2026; author Larry Ewing with The GIMP | free with attribution: "Permission to use and/or modify this image is granted provided you acknowledge me lewing@isc.tamu.edu and The GIMP if someone asks." | `cd503ad510e16ff2869f959cf57b892bb2175a6874ff696b495bd94fd7db9743` | 0.96 |

`share` is the size of the logo as a share of the tile, as set in `tools/gen-logos.sh`, so that all marks look
equally large (full squares smaller, triangles and wide shapes larger).

The Omarchy mark is single-coloured; Omarchy colours it with the foreground colour of the theme. Here it uses the
colour of the official Omarchy word mark (`default/plymouth/logo.png`, Tokyo Night green #9ECE6A).

Fedora and Manjaro come from Commons, where they were vectorised again after the official logo. On 19.11.2026 the
official sources could not be used: fedoraproject.org only offers versions with the word mark, docs.fedoraproject.org
could not be fetched because of a bot block (Anubis), and gitlab.manjaro.org answered with 502.

### Visibility on black

Checked on #121212 tiles at 44 and 56 px. Ubuntu and NixOS are in their official white versions. Debian (ruby red)
is visible on black but has low contrast; Debian has no official light version of the Open Use Logo. Tux has black
areas that merge with the background; he stays recognisable by his belly, face and feet. All others are clearly
visible.

### Not included

- **Arch Linux:** not built in and not part of the published repository. The official crystal mark from the
  artwork archive https://sources.archlinux.org/other/artwork/archlinux-artwork-1.6.tar.gz (2010, SHA-256 of the
  archive `9c6e7faea0ed66bf6ed64b134fad6316161cf146779e4e2f4cd95c644066aab2`, file
  `icons/archlinux-icon-crystal-256.svg`, SHA-256 `9f3f7e6a0b9e789b13e764931623a95eb2aa6829dc7360c8577a17960ea1de80`)
  is licensed under CC BY-NC-SA 3.0 (`COPYING` in the archive), and the trademark policy (`TRADEMARKS`) allows only
  non-commercial use. The BootBox may also be passed on commercially, so Arch appears as a letter tile. You can
  upload the logo yourself as a custom image; its licence then applies to your copy. Today's website shows the flat
  version only together with the word mark.
- **SteamOS:** no file with a clear origin. In its press area (steamdeck.com/en/press) Valve only offers Steam Deck
  logos; the Commons file `SteamOS_logo.svg` is a word mark uploaded as a user's own work without a source. Valve's
  trademark rules are also narrow.

## Trademarks and licence

The logos are trademarks of their owners and are **not** covered by the GPL of the project
([LICENSES/LicenseRef-OS-Logos.txt](../../LICENSES/LicenseRef-OS-Logos.txt)). The BootBox shows them only to name
the respective system (nominative use) and claims no affiliation with the owners. Whoever passes the BootBox on is
responsible for following the trademark rules. Every logo can be replaced with a custom image in the web interface.

## Trademark guidelines

All built-in logos appear only next to the name of the system they stand for and label it on the box, in the web
interface and in the boot menu. They are not used as a logo of the BootBox or of Trap5 and are not sold
separately. Debian (Open Use Logo) and NixOS (brand guide) explicitly provide for this kind of use.

Required when passing it on: attribution for Tux (Larry Ewing, The GIMP), NixOS (CC BY 4.0), Linux Mint
(CC BY 3.0), openSUSE and Debian (CC BY-SA 3.0 or LGPL). This file serves as that attribution.
