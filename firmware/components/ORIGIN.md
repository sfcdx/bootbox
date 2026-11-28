# Origin of the drivers

`esp_lcd_jd9853` (display) and `esp_lcd_touch_axs5106` (touch) come from the Waveshare demo package for the
ESP32-C6-Touch-LCD-1.47 (`ESP32-C6-Touch-LCD-1.47-Demo.zip`, folder `ESP-IDF/01_factory/components`, downloaded on
2026-11-19 from files.waveshare.com). The files carry the header "SPDX-License-Identifier: Apache-2.0" (derived from
Espressif drivers). Changed: `CMakeLists.txt` (dependencies for ESP-IDF 5.5 and the component manager),
`idf_component.yml`, and in `esp_lcd_touch_axs5106.c` a failed I2C read now reports "not touched" instead of an
error, so a single glitch cannot restart the box.

`core` and `ui` are the BootBox's own code.
