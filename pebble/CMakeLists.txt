# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The Pebble watch firmware, an application of PebbleOS.
#
#   cmake -B build -GNinja -S pebble -DBOARD=asterix
#   cmake --build build
#
# Pass Kconfig overrides the same way: -DCONFIG_RELEASE=y. See
# docs/development/build_system/index.md.

cmake_minimum_required(VERSION 3.20)

find_package(PebbleOS REQUIRED HINTS ${CMAKE_CURRENT_SOURCE_DIR}/..)
project(pebble LANGUAGES C ASM)

# The SDK platform the firmware offers apps: the one of Kconfig.platform its
# settings for the board pick. Tools are told it by name, and find what it
# is like in tools/pebble_sdk_platform.py.
set(PBL_PLATFORM_NAME ${CONFIG_PLATFORM_NAME})
message(STATUS "Platform: ${PBL_PLATFORM_NAME}")

# The oldest SDK whose apps run: 2.x apps are black and white, and
# rectangular.
if(CONFIG_PLATFORM_COLOR OR CONFIG_PLATFORM_ROUND)
  set(PBL_MIN_SDK_VERSION 3)
else()
  set(PBL_MIN_SDK_VERSION 2)
endif()

# The recovery firmware is selected with -DVARIANT=prf, which loads
# prj_prf.conf; keep the two spellings in sync.
if(VARIANT STREQUAL "prf" AND NOT CONFIG_RECOVERY_FW)
  message(FATAL_ERROR "VARIANT=prf but CONFIG_RECOVERY_FW is not set")
endif()

include(gettext)
include(nanopb)
include(resources)

# The app SDK, the firmware's own.
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(native_sdk)
include(sdk)

# The apps are the watch's whether they run natively or interpreted, so the
# SDK to build them with can be packaged from both.
if(CONFIG_APP_SDK)
  pbl_native_sdk()
  add_dependencies(pbl_generated_headers pbl_native_sdk)
  set(PBL_FIRMWARE_SOURCES ${PBL_PEBBLE_AUTO_C})
  pbl_sdk()
endif()

# The syscalls that still check their arguments by hand; the firmware link
# is checked against them. See docs/sdk/exporting.md.
set(PBL_LEGACY_SYSCALLS ${CMAKE_CURRENT_SOURCE_DIR}/syscall/legacy_syscalls.txt)

# Samsa runs the apps built against the SDK generated above.
if(CONFIG_SAMSA)
  add_subdirectory(${PBL_BASE}/third_party/samsa ${CMAKE_BINARY_DIR}/third_party/samsa)
  add_subdirectory(samsa ${CMAKE_BINARY_DIR}/pebble/samsa)
endif()

# JavaScript apps run on the Moddable XS engine.
if(CONFIG_MODDABLE_XS)
  add_subdirectory(${PBL_BASE}/third_party/moddable ${CMAKE_BINARY_DIR}/third_party/moddable)
endif()

# The firmware's directories build under pebble/, where the generators and
# the SDK tools expect what they generate.
set(pebble_bin ${CMAKE_BINARY_DIR}/pebble)
file(MAKE_DIRECTORY ${pebble_bin})
pbl_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR} ${pebble_bin})

set(dirs
  shell
  services
  applib
  mfg
  debug
  kernel
  popups
  process_management
  process_state
  resource
  subsys
  syscall
  system
  apps/core
)
if(CONFIG_RECOVERY_FW)
  list(APPEND dirs apps/prf)
else()
  list(APPEND dirs apps)
endif()
foreach(dir ${dirs})
  add_subdirectory(${dir} ${pebble_bin}/${dir})
endforeach()

file(GLOB sources CONFIGURE_DEPENDS *.c)
target_sources(app PRIVATE ${sources})

if(NOT CONFIG_RECOVERY_FW)
  # One universal catalog, independent of board and enabled services.
  file(GLOB_RECURSE pot_sources CONFIGURE_DEPENDS *.c *.h *.def)
  pbl_firmware_pot(${PROJECT_BINARY_DIR}/pebbleos.pot ${pot_sources}
    EXCLUDE apps/prf/** apps/samples/** apps/stored/**)
endif()

# The stored apps are built for the watch, which the recovery firmware runs
# none on.
if(NOT CONFIG_RECOVERY_FW AND NOT CONFIG_SOC_POSIX)
  add_subdirectory(apps/stored ${pebble_bin}/apps/stored)
endif()

# In a browser, the watch of the platform around the display.
if(CONFIG_POSIX_EMSCRIPTEN)
  set(PBL_EMSCRIPTEN_FRAME ${CONFIG_PLATFORM_NAME})
  configure_file(emscripten/shell.html ${PROJECT_BINARY_DIR}/shell.html @ONLY)
  file(GLOB frames emscripten/frames/${CONFIG_PLATFORM_NAME}/*.png)
  pbl_emscripten_page(SHELL ${PROJECT_BINARY_DIR}/shell.html FILES ${frames})
endif()

# The bootloader each watch boots the firmware with, flashed ahead of it.
set(bootloader_asterix p2d-bootloader.hex)
set(bootloader_getafix pr2-bootloader.hex)
set(bootloader_obelix pt2-bootloader.hex)
if(bootloader_${PBL_BOARD_NAME})
  pbl_image(bootloader
    HEX ${PBL_BASE}/third_party/bootloaders/pebbleos-bootloaders/${bootloader_${PBL_BOARD_NAME}}
    PARTITION bootloader)
endif()

if(CONFIG_RECOVERY_FW)
  pbl_resources(BUILTIN_ONLY)
else()
  pbl_resources()
endif()
