<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# BootBox Stand

Desk stand for the Waveshare ESP32-C6-Touch-LCD-1.47. A flat base with a holder on top that tilts the display back
by 30 degrees. It prints in one piece; a shadow gap makes it look like two parts. The USB-C cable leaves the module
straight down and then runs backwards in a channel under the base, so there is no visible hole on top.

![BootBox Stand from the side](../images/stand-side.png)

## Files

| File | Use |
|---|---|
| [`hardware/stand/stand.stl`](../../hardware/stand/stand.stl) | for slicing |
| [`hardware/stand/stand.step`](../../hardware/stand/stand.step) | for further design work (FreeCAD, Fusion, Onshape ...) |
| [`hardware/stand/images/`](../../hardware/stand/images/) | views from the front, front left, side, back and bottom, and a close-up of the logo |

## Printing

- Standing on its bottom, **no supports, no brim**.
- PLA or PLA+, 0.4 mm nozzle, 0.16 mm layers, otherwise your slicer's standard profile.
- About 24 g of filament and a little over an hour of print time.
- The module pocket has 0.1 mm clearance. If your printer prints tight, adjust the pocket with a bit of sandpaper.

## Assembly

1. Route the USB-C cable from below through the channel in the base to the front and plug it into the module.
   There is room for plugs with strain relief up to 29 mm long.
2. Press the module into the pocket, display facing forward, until the glass is flush with the front. It holds by
   friction.
3. Do not solder pin headers to the module, they would hit the pocket.

## Dimensions

| | |
|---|---|
| Base | 42 x 60 x 10 mm |
| Total height | 76.6 mm |
| Tilt | 30 degrees |
| Bottom edge of the display | about 30 mm above the desk |
| Volume | 36 cm³ |

## Licence

The CAD files are licensed under the CERN Open Hardware Licence v2, Strongly Reciprocal (CERN-OHL-S-2.0,
[`LICENSES/CERN-OHL-S-2.0.txt`](../../LICENSES/CERN-OHL-S-2.0.txt)). You may print, modify and sell the stand;
modified designs are shared under the same licence.
