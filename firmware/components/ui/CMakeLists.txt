# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Without a display (CONFIG_BOOTBOX_DISPLAY=n) the component stays empty and LVGL is not part of the build.
# Fonts and logos come from firmware/generated/ (tools/generate.sh).
set(SOURCES "")
if(CONFIG_BOOTBOX_DISPLAY)
    file(GLOB GENERATED "${CMAKE_CURRENT_LIST_DIR}/../../generated/fonts/*.c"
                        "${CMAKE_CURRENT_LIST_DIR}/../../generated/logos/*.c")
    set(SOURCES "bb_ui.c" "bb_splash.c" ${GENERATED})
endif()
idf_component_register(SRCS ${SOURCES}
                       INCLUDE_DIRS "include"
                       REQUIRES core)
if(CONFIG_BOOTBOX_DISPLAY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LV_LVGL_H_INCLUDE_SIMPLE)
    target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
endif()
