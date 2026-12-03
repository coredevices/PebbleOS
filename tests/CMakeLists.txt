# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# PebbleOS unit tests.
#
#   cmake -B build-test -S tests -GNinja
#   cmake --build build-test
#   ctest --test-dir build-test --output-on-failure
#
# These build for the host, not the watch, so they are their own project
# with their own build directory; the firmware build is the one rooted at
# the repository's top-level CMakeLists.txt.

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

option(PBL_TEST_IMAGES "Build the image fixtures the graphics tests render against" ON)
option(PBL_TEST_COVERAGE "Instrument the tests for gcov/lcov coverage" OFF)
set(PBL_TEST_IMAGE_BATCHES 16 CACHE STRING
    "How many jobs the image fixtures are converted in")

enable_testing()
pbl_init()
pbl_test_init()

add_compile_options(${PBL_TEST_C_FLAGS})
set(PBL_TEST_DEFINES
  "CLAR_FIXTURE_PATH=\"${PBL_BASE}/tests/fixtures/\""
  CONFIG_ANALYTICS=1
  CONFIG_SENSOR_ACCEL=1
  CONFIG_VIBE=1
  CONFIG_ALS=1
  CONFIG_BACKLIGHT=1
  CONFIG_CHARGER=1
  CONFIG_SERVICE_WEATHER=1
  CONFIG_LOG=1
  CONFIG_DEVICE_NAMES=1
  # The flash layout every test sees; it belongs to no platform.
  CONFIG_BOARD_PARTITIONS_DUAL_SLOT=1
  CONFIG_BOOT_PBLBOOT=1
  CONFIG_FIRMWARE_SLOT=0
  CONFIG_BACKLIGHT_STANDARD_INTENSITY=50
  # The tests build the normal firmware.
  CONFIG_SHELL_NORMAL=1
  CONFIG_SHELL_PREFS=1
  CONFIG_SHELL_WATCHFACE=1
  CONFIG_APP_INSTALL=1
  CONFIG_FS=1
  CONFIG_SYSTEM_RESOURCES_PACK=1
  CONFIG_SERVICE_APP_INBOX_SERVICE=1
  CONFIG_SERVICE_APP_MESSAGE=1
  CONFIG_SERVICE_APP_OUTBOX_SERVICE=1
  CONFIG_SERVICE_CLOCK_ENDPOINT=1
  CONFIG_SERVICE_DATA_LOGGING=1
  CONFIG_SERVICE_IMAGING_ENDPOINT=1
  CONFIG_SERVICE_LANGUAGE_PACK=1
  CONFIG_SERVICE_NOTIFICATIONS=1
  CONFIG_SERVICE_PHONE_PP_ENDPOINT=1
  CONFIG_SERVICE_PING_ENDPOINT=1
  CONFIG_SERVICE_PRF_UPDATE_INSTALL=1
  CONFIG_SERVICE_SPEAKER=1
  CONFIG_SERVICE_TIMELINE=1
  CONFIG_SERVICE_TIMEZONE_DATABASE=1
  CONFIG_KERNEL_NUM_PRIORITIES=5
  CONFIG_KERNEL_THREAD_TLS_SLOTS=2
  CONFIG_KERNEL_STACK_ALIGN=8
  CONFIG_KERNEL_MUTEX_LOCK_LR=1
  CONFIG_KERNEL_TICK_HZ=1024
  CONFIG_KERNEL_STACK_GUARD_SIZE=0
  CONFIG_KERNEL_USER_STACK_GUARD_SIZE=0
  CONFIG_APP_THREAD_PRIO=2
  CONFIG_WORKER_THREAD_PRIO=1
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
  CONFIG_SERVICE_BOOT_SPLASH_THREAD_STACK_SIZE=2048
  CONFIG_SERVICE_BOOT_SPLASH_THREAD_PRIO=3
  CONFIG_TASK_WDT_THREAD_PRIO=4
  CONFIG_SERVICE_EVENTED_TIMER_MAX_PER_PROCESS=128
  CONFIG_SERVICE_VIBE_PATTERN_MAX_STEPS=256
  CONFIG_SERVICE_EVENT_SERVICE_MAX_PLUGIN_SERVICES=64
  CONFIG_SERVICE_COMPOSITOR_PARTIAL_FRAMES=1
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

# The generated headers every library may include. The firmware build
# fills this with far more; here it is only the protobuf schemas.
add_custom_target(pbl_generated_headers)

# FIXME: remove include/pbl once all modules use the prefix
pbl_include_directories(${PBL_BASE}/include ${PBL_BASE}/include/pbl)

add_subdirectory(${PBL_BASE}/third_party/nanopb ${CMAKE_BINARY_DIR}/third_party/nanopb)
add_subdirectory(${PBL_BASE}/pebble/services/protobuf_log/proto
                 ${CMAKE_BINARY_DIR}/pebble/services/protobuf_log/proto)
add_subdirectory(${PBL_BASE}/lib/util ${CMAKE_BINARY_DIR}/lib/util)
add_subdirectory(${PBL_BASE}/third_party/speex ${CMAKE_BINARY_DIR}/third_party/speex)
add_subdirectory(${PBL_BASE}/lib/kraepelin ${CMAKE_BINARY_DIR}/lib/kraepelin)
add_subdirectory(${PBL_BASE}/lib/vanhees ${CMAKE_BINARY_DIR}/lib/vanhees)
add_subdirectory(${PBL_BASE}/subsys/crc ${CMAKE_BINARY_DIR}/libcrc)
add_subdirectory(${PBL_BASE}/pebble/tools/pdc2png ${CMAKE_BINARY_DIR}/tools/pdc2png)
set(PBL_PROTO_INCLUDE_DIR ${CMAKE_BINARY_DIR}/pebble/services/protobuf_log/proto)

add_subdirectory(vendor/duma)

# The image fixtures. There are a couple of thousand of them, converted
# in batches so that ninja schedules them alongside the compiles instead
# of a single job running a pool of its own against the build's.
set(pbl_test_images_stamp ${CMAKE_BINARY_DIR}/test_images.stamp)
if(PBL_TEST_IMAGES)
  set(images ${CMAKE_CURRENT_SOURCE_DIR}/test_images)
  file(GLOB fixtures CONFIGURE_DEPENDS ${images}/*)
  list(LENGTH fixtures fixture_count)
  math(EXPR batch_size "(${fixture_count} + ${PBL_TEST_IMAGE_BATCHES} - 1)
                        / ${PBL_TEST_IMAGE_BATCHES}")

  set(stamps "")
  foreach(batch RANGE 1 ${PBL_TEST_IMAGE_BATCHES})
    math(EXPR first "(${batch} - 1) * ${batch_size}")
    if(first GREATER_EQUAL fixture_count)
      break()
    endif()
    list(SUBLIST fixtures ${first} ${batch_size} entries)
    # A fixture may be a directory of SVGs making up one animation; the
    # batch has to rebuild when anything inside it changes.
    set(inputs ${entries})
    foreach(entry ${entries})
      if(IS_DIRECTORY ${entry})
        file(GLOB_RECURSE contents CONFIGURE_DEPENDS ${entry}/*)
        list(APPEND inputs ${contents})
      endif()
    endforeach()

    set(listing ${CMAKE_BINARY_DIR}/test_images.${batch}.txt)
    set(stamp ${CMAKE_BINARY_DIR}/test_images.${batch}.stamp)
    string(REPLACE ";" "\n" contents "${entries}")
    file(CONFIGURE OUTPUT ${listing} CONTENT "${contents}\n")
    add_custom_command(
      OUTPUT ${stamp}
      COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/test_images.py convert
              --src ${images} --out ${PBL_TEST_IMAGE_DIR}
              --files ${listing} --stamp ${stamp}
      DEPENDS ${inputs} ${PBL_BASE}/pebble/tools/cmake/test_images.py
      COMMENT "Converting test image fixtures (${batch}/${PBL_TEST_IMAGE_BATCHES})"
      VERBATIM
    )
    list(APPEND stamps ${stamp})
  endforeach()

  # The reference PDCs are rendered by the pdc2png host tool. Only this
  # step depends on it, so touching the graphics code does not send every
  # other fixture through the converter again.
  add_custom_command(
    OUTPUT ${pbl_test_images_stamp}
    COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/test_images.py pdc
            --src ${images} --out ${PBL_TEST_IMAGE_DIR}
            --pdc2png $<TARGET_FILE:pdc2png> --stamp ${pbl_test_images_stamp}
    DEPENDS ${stamps} pdc2png ${PBL_BASE}/pebble/tools/cmake/test_images.py
    COMMENT "Rendering the reference PDC fixtures"
    VERBATIM
  )
  add_custom_target(pbl_test_images DEPENDS ${pbl_test_images_stamp})
else()
  add_custom_target(pbl_test_images)
endif()

# Tests that fail a render write what they produced here for comparison,
# so the directory starts every run empty.
add_test(NAME pbl_test_failed_dir COMMAND ${CMAKE_COMMAND}
  -DDIR=${PBL_TEST_FAILED_DIR} -P ${PBL_BASE}/tools/cmake/reset_dir.cmake)
set_tests_properties(pbl_test_failed_dir PROPERTIES FIXTURES_SETUP pbl_test_failed_dir)

# Tests that do not build. Kept here rather than deleted, so what is
# missing stays visible.
pbl_test_broken(
  test_graphics_draw_circle_8bit
  test_graphics_fill_circle_8bit
  test_graphics_draw_circle_1bit
  test_graphics_fill_circle_1bit
  test_graphics_draw_line
  test_graphics_draw_rotated_bitmap
  # Crash (round-display segfault) and build (rect/round, platform)
  # issues are fixed; what is left is missing gabbro golden .pbi images
  # that need visual review before they can be regenerated.
)

include(modules.cmake)

# Every directory that declares tests.
file(GLOB_RECURSE pbl_test_dirs CONFIGURE_DEPENDS
     RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} */CMakeLists.txt)
list(SORT pbl_test_dirs)
foreach(list_file ${pbl_test_dirs})
  get_filename_component(dir ${list_file} DIRECTORY)
  # The network tests and the fuzzers build programs of their own
  if(NOT dir STREQUAL "vendor/duma" AND NOT dir MATCHES "^(net|fuzz)/")
    add_subdirectory(${dir})
  endif()
endforeach()

pbl_test_finalize()
