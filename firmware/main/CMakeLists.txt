# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# With a display display.c, without one (CONFIG_BOOTBOX_DISPLAY=n) headless.c (button, status LED)
set(SOURCES "main.c" "settings.c" "net.c" "web.c" "mcp.c" "sdlog.c" "logos.c" "setup.c")
set(GENERATED "${CMAKE_CURRENT_LIST_DIR}/../generated")
if(NOT EXISTS "${GENERATED}/web_logos.c")
    message(FATAL_ERROR "firmware/generated/ is missing: run tools/generate.sh first (or tools/build.sh)")
endif()
list(APPEND SOURCES "${GENERATED}/web_logos.c")
if(CONFIG_BOOTBOX_DISPLAY)
    list(APPEND SOURCES "display.c")
else()
    list(APPEND SOURCES "headless.c")
endif()
idf_component_register(SRCS ${SOURCES}
                       INCLUDE_DIRS "."
                       REQUIRES core ui esp_lcd_jd9853 esp_lcd_touch_axs5106 nvs_flash esp_wifi esp_netif
                                esp_http_server esp_timer app_update json fatfs sdmmc esp_driver_sdspi
                                esp_driver_spi esp_driver_i2c esp_driver_ledc esp_driver_gpio lwip spi_flash esp_partition esp_rom
                       EMBED_FILES "../../web/index.html" "../../web/setup.html" "../../assets/fonts/worksans.woff2")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation) # snprintf truncates on purpose
