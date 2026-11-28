# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "1.0.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Variant without a display: its own lock file, so the variants do not rewrite each other's
if(BOOTBOX_VARIANT AND NOT BOOTBOX_VARIANT STREQUAL "standard")
    idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.${BOOTBOX_VARIANT}.lock")
endif()
project(bootbox)
