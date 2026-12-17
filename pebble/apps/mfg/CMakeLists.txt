# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The Pebble manufacturing firmware: the factory tests, and the shell
# commands the factory writes the manufacturing info with.
#
#   cmake -B build -GNinja -S pebble/apps/mfg -DBOARD=obelix
#   cmake --build build

cmake_minimum_required(VERSION 3.20)

find_package(PebbleOS REQUIRED HINTS ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
project(mfg LANGUAGES C ASM)

include(${PBL_BASE}/pebble/cmake/pebble.cmake)

pebble_app_registry(${CMAKE_CURRENT_SOURCE_DIR}/system_app_registry_list.json)

file(GLOB sources CONFIGURE_DEPENDS *.c)
list(REMOVE_ITEM sources
  ${CMAKE_CURRENT_SOURCE_DIR}/mfg_audio.c
  ${CMAKE_CURRENT_SOURCE_DIR}/mfg_hrm_ctr_leakage_obelix.c
  ${CMAKE_CURRENT_SOURCE_DIR}/mfg_mic.c
  ${CMAKE_CURRENT_SOURCE_DIR}/mfg_mic_getafix.c
  ${CMAKE_CURRENT_SOURCE_DIR}/mfg_speaker.c
  ${CMAKE_CURRENT_SOURCE_DIR}/mfg_touch.c
)
target_sources(app PRIVATE ${sources})
if(CONFIG_AUDIO)
  target_sources(app PRIVATE mfg_audio.c)
endif()
if(CONFIG_BOARD_GETAFIX)
  target_sources(app PRIVATE mfg_mic_getafix.c)
endif()
if(CONFIG_MFG_HRM_CTR_LEAKAGE)
  target_sources(app PRIVATE mfg_hrm_ctr_leakage_obelix.c)
endif()
if(CONFIG_SPEAKER)
  target_sources(app PRIVATE mfg_speaker.c)
endif()
if(CONFIG_TOUCH)
  target_sources(app PRIVATE mfg_touch.c)
endif()
if(CONFIG_MIC AND CONFIG_SPEAKER)
  target_sources(app PRIVATE mfg_mic.c)
endif()

pbl_resources(BUILTIN_ONLY)
pbl_bundle()
