# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The cross toolchain, named by the prefix of its tools, as in
# CROSS_COMPILE=/opt/arm/bin/arm-none-eabi-. A prefix given with -D<var> or in
# the environment is used as is, one without a directory being looked up on
# PATH. Otherwise the first of the target tuples the caller lists whose gcc is
# found is used: our SDK's tuple ahead of the ones of external toolchains, each
# searched in the PebbleOS SDK, then on PATH. The result is cached as a full
# path prefix, which build steps pass on to the tools they run.

include_guard(GLOBAL)

include(${CMAKE_CURRENT_LIST_DIR}/pebbleos_sdk.cmake)

set(PBL_ARM_TUPLES arm-pebbleos-eabi arm-none-eabi)
set(PBL_RISCV_TUPLES riscv64-pebbleos-elf riscv64-unknown-elf riscv-none-elf)

function(pbl_find_cross_compile var)
  if(${var})
    set(prefix ${${var}})
  elseif(NOT "$ENV{${var}}" STREQUAL "")
    set(prefix $ENV{${var}})
  else()
    set(prefix "")
    foreach(tuple ${ARGN})
      set(hints "")
      if(PEBBLEOS_SDK_ROOT)
        set(hints ${PEBBLEOS_SDK_ROOT}/${tuple}/bin)
      endif()
      find_program(PBL_GCC_${tuple} ${tuple}-gcc HINTS ${hints})
      if(PBL_GCC_${tuple})
        string(REGEX REPLACE "gcc$" "" prefix ${PBL_GCC_${tuple}})
        break()
      endif()
    endforeach()
    if(NOT prefix)
      list(JOIN ARGN ", " tuples)
      message(FATAL_ERROR "No ${tuples} toolchain found: install the PebbleOS "
                          "SDK, put one on PATH or pass -D${var}=<prefix>")
    endif()
  endif()

  get_filename_component(dir ${prefix} DIRECTORY)
  if(NOT dir)
    find_program(PBL_GCC_${var} ${prefix}gcc REQUIRED)
    string(REGEX REPLACE "gcc$" "" prefix ${PBL_GCC_${var}})
  elseif(NOT EXISTS ${prefix}gcc)
    message(FATAL_ERROR "${var}: no ${prefix}gcc")
  endif()

  if(NOT "${prefix}" STREQUAL "$CACHE{${var}}")
    message(STATUS "Cross toolchain: ${prefix}")
  endif()
  set(${var} ${prefix} CACHE STRING "Prefix of the cross toolchain's tools" FORCE)
endfunction()

# The tools of the toolchain CROSS_COMPILE names, for a toolchain file.
macro(pbl_cross_toolchain)
  get_filename_component(_pbl_dir ${CROSS_COMPILE} DIRECTORY)
  get_filename_component(_pbl_name ${CROSS_COMPILE} NAME)
  foreach(_pbl_tool
      C_COMPILER:gcc ASM_COMPILER:gcc AR:gcc-ar RANLIB:gcc-ranlib OBJCOPY:objcopy OBJDUMP:objdump
      SIZE:size NM:nm READELF:readelf ADDR2LINE:addr2line)
    string(REPLACE ":" ";" _pbl_tool ${_pbl_tool})
    list(GET _pbl_tool 0 _pbl_var)
    list(GET _pbl_tool 1 _pbl_exe)
    find_program(CMAKE_${_pbl_var} ${_pbl_name}${_pbl_exe} PATHS ${_pbl_dir} NO_DEFAULT_PATH
      REQUIRED)
  endforeach()
  find_program(PBL_GDB NAMES pebble-gdb ${_pbl_name}gdb-py ${_pbl_name}gdb HINTS ${_pbl_dir}
    DOC "gdb of the cross toolchain, for 'pbl debug'")

  # try_compile projects re-read the toolchain file with their own cache.
  list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES CROSS_COMPILE)

  # The firmware supplies its own startup code and links against a linker
  # script that is only generated later, so a full link test cannot succeed.
  set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

  # Deterministic archives: no timestamps or UIDs inside .a files.
  set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> qcsD <TARGET> <LINK_FLAGS> <OBJECTS>")
  set(CMAKE_C_ARCHIVE_APPEND "<CMAKE_AR> qsD <TARGET> <LINK_FLAGS> <OBJECTS>")
  set(CMAKE_C_ARCHIVE_FINISH "<CMAKE_RANLIB> -D <TARGET>")

  set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
  set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
  set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
  set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
endmacro()
