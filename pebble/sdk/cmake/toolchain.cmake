# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The toolchain apps are built with: the one installed next to the SDK
# first, then whatever PATH has. Which one depends on the ABI the build
# compiles for, the first one's unless the project's configuration, read
# before this, says otherwise.

set(CMAKE_SYSTEM_NAME Generic)

if(NOT PEBBLE_ABI_PREFIXES)
  set(PEBBLE_ABI armv7m)
  set(PEBBLE_ABI_TOOLCHAIN arm-none-eabi)
  set(PEBBLE_ABI_PREFIXES arm-none-eabi-)
endif()
# What projects know the first ABI's processor by
if(PEBBLE_ABI STREQUAL "armv7m")
  set(CMAKE_SYSTEM_PROCESSOR arm)
else()
  set(CMAKE_SYSTEM_PROCESSOR ${PEBBLE_ABI})
endif()
# The compiler checks configure projects of their own.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
  PEBBLE_ABI PEBBLE_ABI_TOOLCHAIN PEBBLE_ABI_PREFIXES)

get_filename_component(_pebble_toolchain
  ${CMAKE_CURRENT_LIST_DIR}/../../../toolchain/${PEBBLE_ABI_TOOLCHAIN}/bin ABSOLUTE)

# The toolchain next to the SDK, or else the first of the ABI's toolchains
# PATH has.
foreach(where "PATHS;${_pebble_toolchain};NO_DEFAULT_PATH" "")
  foreach(prefix ${PEBBLE_ABI_PREFIXES})
    find_program(PEBBLE_GCC ${prefix}gcc ${where})
  endforeach()
endforeach()
if(NOT PEBBLE_GCC)
  list(TRANSFORM PEBBLE_ABI_PREFIXES APPEND gcc OUTPUT_VARIABLE _pebble_compilers)
  list(JOIN _pebble_compilers ", " _pebble_compilers)
  message(FATAL_ERROR
    "No compiler for ${PEBBLE_ABI} (${_pebble_compilers}) in ${_pebble_toolchain} "
    "or on PATH")
endif()
get_filename_component(_pebble_bin ${PEBBLE_GCC} DIRECTORY)
get_filename_component(_pebble_prefix ${PEBBLE_GCC} NAME)
string(REGEX REPLACE "gcc(\\.exe)?$" "" _pebble_prefix ${_pebble_prefix})

foreach(tool gcc-ar gcc-ranlib objcopy size)
  string(TOUPPER ${tool} var)
  string(REPLACE "-" "_" var ${var})
  find_program(PEBBLE_${var} ${_pebble_prefix}${tool} HINTS ${_pebble_bin} ${_pebble_toolchain})
  if(NOT PEBBLE_${var})
    message(FATAL_ERROR "No ${_pebble_prefix}${tool} beside ${PEBBLE_GCC}")
  endif()
endforeach()

set(CMAKE_C_COMPILER ${PEBBLE_GCC})
set(CMAKE_AR ${PEBBLE_GCC_AR})
set(CMAKE_RANLIB ${PEBBLE_GCC_RANLIB})
set(CMAKE_OBJCOPY ${PEBBLE_OBJCOPY})
set(CMAKE_SIZE ${PEBBLE_SIZE})

# Deterministic archives: no timestamps or UIDs inside packages' .a files.
set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> qcsD <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_APPEND "<CMAKE_AR> qsD <TARGET> <LINK_FLAGS> <OBJECTS>")
set(CMAKE_C_ARCHIVE_FINISH "<CMAKE_RANLIB> -D <TARGET>")

# Apps link against a linker script the build generates.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
