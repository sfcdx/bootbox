# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.16)
project(bootbox_sim C)
set(CMAKE_C_STANDARD 11)
option(BB_SPLASH_ONLY "Build only the splash harness (tools/sim/splash.sh)" OFF)

set(LV_CONF_PATH ${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h CACHE STRING "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
add_subdirectory(${LVGL_DIR} lvgl EXCLUDE_FROM_ALL)
target_include_directories(lvgl PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware)
if(NOT BB_SPLASH_ONLY)
    file(GLOB GENERATED ${FW}/generated/fonts/*.c ${FW}/generated/logos/*.c)
    file(GLOB UI ${FW}/components/ui/*.c)
    add_executable(bootbox_sim sim_main.c ${FW}/components/core/bb_core.c ${UI} ${GENERATED})
    target_include_directories(bootbox_sim PRIVATE ${FW}/components/core/include ${FW}/components/ui/include)
    target_compile_options(bootbox_sim PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(bootbox_sim lvgl m)
endif()

# Splash harness: only LVGL, the splash and the brand image (tools/sim/splash.sh)
add_executable(bootbox_splash splash_main.c ${FW}/components/ui/bb_splash.c ${FW}/generated/logos/bb_brand_96.c)
target_include_directories(bootbox_splash PRIVATE ${FW}/components/ui/include)
target_compile_options(bootbox_splash PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(bootbox_splash lvgl m)
