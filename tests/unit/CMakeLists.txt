# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# PebbleOS unit tests.
#
#   cmake -B build-test -S tests/unit -GNinja [-DPBL_TEST_ROOTS=tests/unit;...]
#   cmake --build build-test
#   ctest --test-dir build-test --output-on-failure
#
# These build for the host, not the device, so they are their own project
# with their own build directory. It builds the tests of the test roots
# PBL_TEST_ROOTS names, relative to the repository, this one among them
# or not: the others build on what it sets up; see pbl_test.cmake.

cmake_minimum_required(VERSION 3.21)

get_filename_component(PBL_BASE ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
list(APPEND CMAKE_MODULE_PATH ${PBL_BASE}/cmake/modules)

# The tests are C23, which GCC takes from version 14 on: clang is the
# compiler when none is given, as the distributions' GCC may be older.
if(NOT CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
  set(CMAKE_C_COMPILER clang)
endif()

find_program(CCACHE ccache)
if(CCACHE)
  set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE})
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(pebbleos-tests LANGUAGES C)

option(PBL_TEST_COVERAGE "Instrument the tests for gcov/lcov coverage" OFF)
set(PBL_TEST_ROOTS tests/unit CACHE STRING "Test roots, relative to the repository")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(PYTHON_EXECUTABLE ${Python3_EXECUTABLE})

include(extensions)
include(pbl_test.cmake)

pbl_test_init()

# What every test sees, in the order the compiler must find it: the
# overrides, stubs and fakes ahead of the sources.
set(PBL_TEST_INCLUDES_HEAD
  include
)
set(PBL_TEST_INCLUDES_TAIL
  tests/unit/support/overrides/default
  tests/unit/support/stubs
  tests/unit/support/fakes
  tests/unit/support/includes
  include
  kernel/arch/posix/include
  subsys
  third_party/fff/fff
)
set(PBL_TEST_STUB_DIRS tests/unit/support/stubs/default)
set(PBL_TEST_OVERRIDE_DIRS tests/unit/support/overrides)
set(PBL_TEST_FIXTURE_DIR tests/unit/support/fixtures)

# The configuration the sources under test expect; no Kconfig runs for
# the tests.
set(PBL_TEST_DEFINES
  # Drivers
  CONFIG_ALS=1
  CONFIG_BACKLIGHT=1
  CONFIG_CHARGER=1
  CONFIG_DEVICE_NAMES=1
  CONFIG_SENSOR_ACCEL=1
  CONFIG_VIBE=1
  # Flash layout, the same for every test: it belongs to no board.
  CONFIG_BOARD_PARTITIONS_DUAL_SLOT=1
  CONFIG_FIRMWARE_SLOT=0
  # Kernel
  CONFIG_KERNEL_MUTEX_LOCK_LR=1
  CONFIG_KERNEL_NUM_PRIORITIES=5
  CONFIG_KERNEL_STACK_ALIGN=8
  CONFIG_KERNEL_STACK_GUARD_SIZE=0
  CONFIG_KERNEL_THREAD_TLS_SLOTS=2
  CONFIG_KERNEL_TICK_HZ=1024
  CONFIG_KERNEL_USER_STACK_GUARD_SIZE=0
  CONFIG_KERNEL_SYS_WORKQ=1
  CONFIG_KERNEL_SYS_WORKQ_BOOST_PRIO=3
  CONFIG_KERNEL_SYS_WORKQ_CALLS=30
  CONFIG_KERNEL_SYS_WORKQ_CALL_TIMEOUT_MS=3000
  CONFIG_KERNEL_SYS_WORKQ_PRIO=1
  CONFIG_KERNEL_SYS_WORKQ_STACK_SIZE=4096
  CONFIG_KERNEL_SYS_WORKQ_HIGH=1
  CONFIG_KERNEL_SYS_WORKQ_HIGH_CALLS=5
  CONFIG_KERNEL_SYS_WORKQ_HIGH_CALL_TIMEOUT_MS=50
  CONFIG_KERNEL_SYS_WORKQ_HIGH_PRIO=4
  CONFIG_KERNEL_SYS_WORKQ_HIGH_STACK_SIZE=1380
  # Subsystems
  CONFIG_ANALYTICS=1
  CONFIG_FS=1
  CONFIG_LOG=1
  CONFIG_TASK_WDT_THREAD_PRIO=4
)

# The libraries tests link.
add_subdirectory(${PBL_BASE}/lib/util ${CMAKE_BINARY_DIR}/libutil)
add_subdirectory(${PBL_BASE}/lib/kraepelin ${CMAKE_BINARY_DIR}/libkraepelin)
add_subdirectory(${PBL_BASE}/lib/vanhees ${CMAKE_BINARY_DIR}/libvanhees)
add_subdirectory(${PBL_BASE}/subsys/crc ${CMAKE_BINARY_DIR}/libcrc)
add_subdirectory(support/vendor/duma)

include(modules.cmake)

pbl_test_add_roots(${PBL_TEST_ROOTS})

pbl_test_finalize()
