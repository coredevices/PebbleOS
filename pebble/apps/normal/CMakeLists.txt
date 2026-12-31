# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The Pebble watch firmware, an application of PebbleOS.
#
#   cmake -B build -GNinja -S pebble/apps/normal -DBOARD=asterix
#   cmake --build build
#
# Pass Kconfig overrides the same way: -DCONFIG_RELEASE=y. See
# docs/development/build_system/index.md.

cmake_minimum_required(VERSION 3.20)

find_package(PebbleOS REQUIRED HINTS ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
project(normal LANGUAGES C ASM)

set(FREEINK_SYSTEM_DIR "" CACHE PATH "Optional FreeInkType model directory")
set(FREEINK_SYSTEM_ZIP "" CACHE FILEPATH "Optional prebuilt FreeInkType archive")
if(FREEINK_SYSTEM_ZIP)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FREEINK_SYSTEM_ZIP}")
  include(${PBL_BASE}/pebble/cmake/freeink.cmake)
endif()
if(FREEINK_SYSTEM_DIR)
  if(NOT CONFIG_SYSTEM_RESOURCES_PACK)
    message(FATAL_ERROR "FreeInk needs system resources")
  endif()
  set(freeink_manifest "${FREEINK_SYSTEM_DIR}/manifest.json")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${freeink_manifest}")
  file(READ "${freeink_manifest}" freeink_info)
  string(JSON freeink_menus GET "${freeink_info}" menus)
  pbl_include_directories("${FREEINK_SYSTEM_DIR}")
  pbl_compile_definitions(PEBBLE_FREEINK=1)
  if(freeink_menus)
    pbl_compile_definitions(PEBBLE_FREEINK_MENUS=1)
  endif()
endif()

include(${PBL_BASE}/pebble/cmake/pebble.cmake)

# The app SDK, the firmware's own.
include(native_sdk)

# The apps are the watch's whether they run natively or interpreted, so the
# SDK to build them with can be packaged from both.
if(CONFIG_APP_SDK)
  pbl_native_sdk()
  add_dependencies(pbl_generated_headers pbl_native_sdk)
  set(PBL_FIRMWARE_SOURCES ${PBL_PEBBLE_AUTO_C})
endif()

# Samsa runs the apps built against the SDK generated above.
if(CONFIG_SAMSA)
  add_subdirectory(${PBL_BASE}/third_party/samsa ${CMAKE_BINARY_DIR}/third_party/samsa)
  add_subdirectory(samsa ${pebble_bin}/samsa)
endif()

# JavaScript apps run on the Moddable XS engine.
if(CONFIG_MODDABLE_XS)
  add_subdirectory(${PBL_BASE}/third_party/moddable ${CMAKE_BINARY_DIR}/third_party/moddable)
endif()

if(CONFIG_SHELL_SDK)
  pebble_app_registry(${CMAKE_CURRENT_SOURCE_DIR}/shell/sdk/system_app_registry_list.json)
else()
  pebble_app_registry(${CMAKE_CURRENT_SOURCE_DIR}/shell/normal/system_app_registry_list.json)
endif()

add_subdirectory(shell ${pebble_bin}/normal/shell)
add_subdirectory(demo ${pebble_bin}/normal/demo)
add_subdirectory(system ${pebble_bin}/normal/system)
if(CONFIG_SHELL_SDK)
  add_subdirectory(sdk ${pebble_bin}/normal/sdk)
else()
  add_subdirectory(watch ${pebble_bin}/normal/watch)
endif()

target_sources(app PRIVATE main.c)

if(CONFIG_SERVICE_LANGUAGE_PACK)
  # One universal catalog, independent of board and enabled services.
  file(GLOB_RECURSE pot_sources CONFIGURE_DEPENDS
    ${PBL_BASE}/pebble/*.c ${PBL_BASE}/pebble/*.h ${PBL_BASE}/pebble/*.def)
  pbl_firmware_pot(${PROJECT_BINARY_DIR}/pebbleos.pot ${pot_sources}
    EXCLUDE apps/prf/** apps/mfg/**)
endif()

# In a browser, the watch of the platform around the display.
if(CONFIG_POSIX_EMSCRIPTEN)
  set(PBL_EMSCRIPTEN_FRAME ${CONFIG_PLATFORM_NAME})
  configure_file(emscripten/shell.html ${PROJECT_BINARY_DIR}/shell.html @ONLY)
  file(GLOB frames emscripten/frames/${CONFIG_PLATFORM_NAME}/*.png)
  pbl_emscripten_page(SHELL ${PROJECT_BINARY_DIR}/shell.html FILES ${frames})
endif()

if(CONFIG_SYSTEM_RESOURCES_PACK)
  pbl_resources()
else()
  pbl_resources(BUILTIN_ONLY)
endif()
pbl_bundle()
