# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# PebbleOS unit tests.
#
#   cmake -B build-test -S tests -GNinja [-DPBL_TEST_ROOTS=tests;...]
#   cmake --build build-test
#   ctest --test-dir build-test --output-on-failure
#
# These build for the host, not the device, so they are their own project
# with their own build directory. Besides the tests here, it builds those
# of the other test roots PBL_TEST_ROOTS names, relative to the
# repository; see pbl_test.cmake.

cmake_minimum_required(VERSION 3.21)

get_filename_component(PBL_BASE ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
list(APPEND CMAKE_MODULE_PATH ${PBL_BASE}/cmake/modules)

# The tests are built with clang everywhere; some of them lean on its
# diagnostics and on what it accepts.
if(NOT CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
  set(CMAKE_C_COMPILER clang)
endif()

find_program(CCACHE ccache)
if(CCACHE)
  set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE})
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(pebbleos-tests LANGUAGES C)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(PYTHON_EXECUTABLE ${Python3_EXECUTABLE})

include(extensions)
include(pbl_test.cmake)
include(nanopb)

option(PBL_TEST_COVERAGE "Instrument the tests for gcov/lcov coverage" OFF)
set(PBL_TEST_ROOTS tests CACHE STRING "Test roots, relative to the repository")

enable_testing()
pbl_init()
pbl_test_init()

add_compile_options(${PBL_TEST_C_FLAGS})
set(PBL_TEST_DEFINES
  CONFIG_ANALYTICS=1
  CONFIG_SENSOR_ACCEL=1
  CONFIG_VIBE=1
  CONFIG_ALS=1
  CONFIG_BACKLIGHT=1
  CONFIG_CHARGER=1
  CONFIG_LOG=1
  CONFIG_DEVICE_NAMES=1
  # The flash layout every test sees; it belongs to no platform.
  CONFIG_BOARD_PARTITIONS_DUAL_SLOT=1
  CONFIG_FIRMWARE_SLOT=0
  CONFIG_FS=1
  CONFIG_KERNEL_NUM_PRIORITIES=5
  CONFIG_KERNEL_THREAD_TLS_SLOTS=2
  CONFIG_KERNEL_STACK_ALIGN=8
  CONFIG_KERNEL_MUTEX_LOCK_LR=1
  CONFIG_KERNEL_TICK_HZ=1024
  CONFIG_KERNEL_STACK_GUARD_SIZE=0
  CONFIG_KERNEL_USER_STACK_GUARD_SIZE=0
  CONFIG_KERNEL_SYS_WORKQ=1
  CONFIG_KERNEL_SYS_WORKQ_HIGH=1
  CONFIG_KERNEL_SYS_WORKQ_STACK_SIZE=4096
  CONFIG_KERNEL_SYS_WORKQ_PRIO=1
  CONFIG_KERNEL_SYS_WORKQ_BOOST_PRIO=3
  CONFIG_KERNEL_SYS_WORKQ_CALLS=30
  CONFIG_KERNEL_SYS_WORKQ_CALL_TIMEOUT_MS=3000
  CONFIG_KERNEL_SYS_WORKQ_HIGH_CALLS=5
  CONFIG_KERNEL_SYS_WORKQ_HIGH_CALL_TIMEOUT_MS=50
  CONFIG_KERNEL_SYS_WORKQ_HIGH_STACK_SIZE=1380
  CONFIG_KERNEL_SYS_WORKQ_HIGH_PRIO=4
  CONFIG_TASK_WDT_THREAD_PRIO=4
  "UPNG_CONFIG_FILE=\"upng_config.h\""
  UZLIB_CONF_PARANOID_CHECKS=1
  UZLIB_CONF_LENGTHS_IN_STATE=1
)
add_compile_definitions(${PBL_TEST_DEFINES})

if(PBL_TEST_COVERAGE)
  add_compile_options(-fprofile-arcs -ftest-coverage)
  add_link_options(--coverage)
  list(APPEND PBL_TEST_C_FLAGS -fprofile-arcs -ftest-coverage)
endif()

# Apple's ARM64 linker uses chained fixups, which need pointer-aligned
# relocations; packed structs with pointer members cannot supply them.
if(APPLE)
  add_link_options(-Wl,-no_fixup_chains)
endif()

# The generated headers every library may include; the test roots add
# theirs.
add_custom_target(pbl_generated_headers)

# FIXME: remove include/pbl once all modules use the prefix
pbl_include_directories(${PBL_BASE}/include ${PBL_BASE}/include/pbl)

add_subdirectory(${PBL_BASE}/third_party/nanopb ${CMAKE_BINARY_DIR}/third_party/nanopb)
add_subdirectory(${PBL_BASE}/lib/util ${CMAKE_BINARY_DIR}/lib/util)
add_subdirectory(${PBL_BASE}/lib/kraepelin ${CMAKE_BINARY_DIR}/libkraepelin)
add_subdirectory(${PBL_BASE}/lib/vanhees ${CMAKE_BINARY_DIR}/libvanhees)
add_subdirectory(${PBL_BASE}/subsys/crc ${CMAKE_BINARY_DIR}/libcrc)

add_subdirectory(vendor/duma)

include(modules.cmake)

# The network tests and the fuzzers build programs of their own.
pbl_test_add_dirs(EXCLUDE "^(vendor/duma|net|fuzz)(/|$)")

foreach(root ${PBL_TEST_ROOTS})
  get_filename_component(root ${root} ABSOLUTE BASE_DIR ${PBL_BASE})
  if(NOT root STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    file(RELATIVE_PATH rel ${PBL_BASE} ${root})
    add_subdirectory(${root} ${CMAKE_BINARY_DIR}/${rel})
  endif()
endforeach()

pbl_test_finalize()
