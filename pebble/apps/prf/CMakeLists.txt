# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The Pebble recovery firmware: first use, to pair a phone and install the
# main firmware, and the firmware update.
#
#   cmake -B build -GNinja -S pebble/apps/prf -DBOARD=obelix
#   cmake --build build

cmake_minimum_required(VERSION 3.20)

find_package(PebbleOS REQUIRED HINTS ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
project(prf LANGUAGES C ASM)

include(${PBL_BASE}/pebble/cmake/pebble.cmake)

pebble_app_registry(${CMAKE_CURRENT_SOURCE_DIR}/system_app_registry_list.json)

file(GLOB_RECURSE sources CONFIGURE_DEPENDS *.c)
target_sources(app PRIVATE ${sources})

pbl_resources(BUILTIN_ONLY)
pbl_bundle()
