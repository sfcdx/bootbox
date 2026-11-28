<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Another board or display

The BootBox is built in three layers, so that porting stays manageable:

| Layer | Folder | Depends on |
|---|---|---|
| Core: rules, PCs, queue, GRUB responses | `firmware/components/core` | nothing (plain C, also runs on the PC) |
| Interface: pages, tiles, gestures | `firmware/components/ui` | LVGL 9, screen 172 x 320 |
| Platform: display, touch, Wi-Fi, HTTP, storage | `firmware/main` | ESP-IDF 5.5 |

## Another ESP32 board with the same display

The pins are at the top of `firmware/main/display.c` (SPI, display, backlight, I2C, touch) and in
`firmware/main/sdlog.c` (chip select of the microSD card, which shares the SPI bus of the display). Adjust, build, done.

## Another chip (ESP32-S3, ESP32-C3 ...)

`firmware/sdkconfig.defaults`: change `CONFIG_IDF_TARGET`, then `idf.py set-target <chip>`. The core needs nothing.
Check: flash size. The partition table `firmware/partitions.csv` assumes 8 MB (two app slots of 3 MB for
OTA, plus the logo area). The app is about 2.1 MB in size, of which a good 300 KB are built-in logos. With 4 MB flash create two
app slots of 1.9 MB each, leave out the logo area (`firmware/main/logos.c` then switches own logos
off) and shorten the list of built-in logos in `tools/gen-logos.sh` until the app fits.

## Another display

- Driver: Display and touch come through `esp_lcd` (here JD9853 and AXS5106 from `firmware/components`). For a
  different panel, include the matching `esp_lcd` driver and create it in `display.c`.
- Size: The interface is laid out for 172 x 320 in portrait (`BB_UI_WIDTH`, `BB_UI_HEIGHT` in
  `firmware/components/ui/include/bb_ui.h`). Most elements take their widths from these values, but the vertical
  positions are fixed numbers for 320 px (among others `HEADER_H`, `TILES_Y0`, `FOOTER_Y` at the top of `bb_ui.c`
  and the tile spacing in `tiles_build`). With a different height, adjust them there and check the result in the
  simulator. For landscape or round displays, `bb_ui.c` needs its own layouts.
- Without a display: There is a ready-made variant for that (`CONFIG_BOOTBOX_DISPLAY=n`, operated through the web
  interface, API and MCP), see [headless.md](headless.md).

## Testing without the device

- `tools/ci-core.sh`: core tests on the PC.
- `tools/sim/`: the same interface in the simulator without a window, with a virtual finger; produces images of all pages (`bash tools/build.sh sim`, result in `build/sim/images/`).
