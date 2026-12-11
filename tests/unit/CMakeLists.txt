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
option(PBL_TEST_SANITIZE "Check the tests with AddressSanitizer and UBSan" ON)
option(PBL_TEST_FUZZ "Build the fuzzers of the tests with libFuzzer, and no tests to run" OFF)
set(PBL_TEST_ROOTS tests/unit CACHE STRING "Test roots, relative to the repository")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(PYTHON_EXECUTABLE ${Python3_EXECUTABLE})

include(extensions)
include(modules)
include(pbl_test.cmake)

# No Kconfig runs for the tests: these are the modules they build from.
pbl_modules_require(
  fatfs fff libfvad mbedtls nanopb nimble qr_code_generator samsa sbc speex
  tinymt upng uzlib)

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
  ${PBL_MODULES_DIR}/fff
)
set(PBL_TEST_STUB_DIRS tests/unit/support/stubs/default)
set(PBL_TEST_OVERRIDE_DIRS tests/unit/support/overrides)
set(PBL_TEST_FIXTURE_DIR tests/unit/support/fixtures)

# The configuration of the OS headers any test may include; no Kconfig
# runs for the tests. What a single source reads is given by the tests
# building it.
set(PBL_TEST_DEFINES
  # Drivers
  CONFIG_DEVICE_NAMES=1
  # Flash layout, the same for every test: it belongs to no board.
  CONFIG_BOARD_PARTITIONS_DUAL_SLOT=1
  # Kernel
  CONFIG_KERNEL_MUTEX_LOCK_LR=1
  CONFIG_KERNEL_NUM_PRIORITIES=5
  CONFIG_KERNEL_STACK_ALIGN=8
  CONFIG_KERNEL_STACK_GUARD_SIZE=0
  CONFIG_KERNEL_THREAD_TLS_SLOTS=2
  CONFIG_KERNEL_TICK_HZ=1024
  CONFIG_KERNEL_USER_STACK_GUARD_SIZE=0
  # Subsystems
  CONFIG_ANALYTICS=1
  CONFIG_LOG=1
)

# The libraries every test links.
add_subdirectory(${PBL_BASE}/lib/util ${CMAKE_BINARY_DIR}/libutil)
add_subdirectory(${PBL_BASE}/subsys/crc ${CMAKE_BINARY_DIR}/libcrc)

include(modules.cmake)

# The OS's tests, when it is among the roots.
file(REAL_PATH ${CMAKE_CURRENT_SOURCE_DIR} os_root)
if(os_root IN_LIST PBL_TEST_ROOT_DIRS)
  add_subdirectory(boards)
  add_subdirectory(drivers)
  add_subdirectory(infra)
  add_subdirectory(kernel)
  add_subdirectory(lib)
  add_subdirectory(subsys)
endif()

pbl_test_add_roots()

pbl_test_finalize()
