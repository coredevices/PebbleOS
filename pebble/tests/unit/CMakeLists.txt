# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# The application's unit tests: a test root extending what tests/ gives
# every test (see tests/unit/pbl_test.cmake), and the tests of the application
# sources directly in pebble/.

option(PBL_TEST_IMAGES "Build the image fixtures the graphics tests render against" ON)
set(PBL_TEST_IMAGE_BATCHES 16 CACHE STRING
    "How many jobs the image fixtures are converted in")

set(root pebble/tests/unit)

list(PREPEND PBL_TEST_INCLUDES_TAIL
  ${root}/support/overrides/default
  ${root}/support/stubs
  ${root}/support/fakes
  ${root}
)
list(APPEND PBL_TEST_INCLUDES_TAIL
  pebble/subsys/graphics/draw
  pebble/include
  pebble/apps/common
  pebble
  ${CMAKE_BINARY_DIR}/pebble/services/protobuf_log/proto
  third_party/nanopb/nanopb
  third_party/tinymt/TinyMT/tinymt
  third_party/upng
  third_party/upng/upng
  third_party/uzlib/uzlib/src
)
list(APPEND PBL_TEST_DEFINES
  # Third-party libraries
  "UPNG_CONFIG_FILE=\"upng_config.h\""
  UZLIB_CONF_LENGTHS_IN_STATE=1
  UZLIB_CONF_PARANOID_CHECKS=1
  # Drivers and flash layout
  CONFIG_ALS=1
  CONFIG_BACKLIGHT=1
  CONFIG_CHARGER=1
  CONFIG_SENSOR_ACCEL=1
  CONFIG_HAPTICS=1
  CONFIG_FIRMWARE_SLOT=0
  CONFIG_FS=1
  # The tests build the normal firmware.
  CONFIG_SHELL_NORMAL=1
  CONFIG_SHELL_PREFS=1
  CONFIG_SHELL_WATCHFACE=1
  CONFIG_APP_INSTALL=1
  CONFIG_SYSTEM_RESOURCES_PACK=1
  CONFIG_GRAPHICS=1
  CONFIG_GRAPHICS_DRAW=1
  CONFIG_GRAPHICS_FONTS=1
  CONFIG_GRAPHICS_TEXT=1
  CONFIG_GRAPHICS_ANIMATION=1
  CONFIG_GRAPHICS_UI=1
  CONFIG_GRAPHICS_TEXT_EXTRA_FONTS=4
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
  CONFIG_SERVICE_WEATHER=1
  CONFIG_BOOT_PBLBOOT=1
  CONFIG_BACKLIGHT_STANDARD_INTENSITY=50
  CONFIG_BACKLIGHT_BATTERY_SAVER_INTENSITY=10
  CONFIG_APP_THREAD_PRIO=2
  CONFIG_WORKER_THREAD_PRIO=1
  CONFIG_SERVICE_BOOT_SPLASH_THREAD_STACK_SIZE=2048
  CONFIG_SERVICE_BOOT_SPLASH_THREAD_PRIO=3
  CONFIG_SERVICE_EVENTED_TIMER_MAX_PER_PROCESS=128
  CONFIG_SERVICE_VIBE_PATTERN_MAX_STEPS=256
  CONFIG_SERVICE_PLUGIN_SERVICE_MAX_SERVICES=64
  CONFIG_SERVICE_COMPOSITOR_PARTIAL_FRAMES=1
)
list(APPEND PBL_TEST_STUB_DIRS ${root}/support/stubs/default)
list(PREPEND PBL_TEST_OVERRIDE_DIRS ${root}/support/overrides)
set(PBL_TEST_FIXTURE_DIR ${root}/support/fixtures)

# The SDK platform a test builds for: its Kconfig.platform symbols and
# colour depth, as tests load no defconfig. No board symbol is defined.
function(_pebble_test_platform platform out_defines out_bitdepth)
  get_property(defines GLOBAL PROPERTY PEBBLE_TEST_PLATFORM_${platform})
  if(NOT defines)
    execute_process(
      COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/platform_config.py ${platform}
      RESULT_VARIABLE ret
      OUTPUT_VARIABLE defines
    )
    if(NOT ret EQUAL 0)
      message(FATAL_ERROR "Cannot evaluate test platform '${platform}'")
    endif()
    set_property(GLOBAL PROPERTY PEBBLE_TEST_PLATFORM_${platform} "${defines}")
    set_property(DIRECTORY ${CMAKE_SOURCE_DIR} APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
      ${PBL_BASE}/pebble/Kconfig.platform ${PBL_BASE}/pebble/platforms/Kconfig.${platform}
      ${PBL_BASE}/pebble/tools/cmake/platform_config.py
      ${PBL_BASE}/pebble/tools/pebble_sdk_platform.py)
  endif()

  if("CONFIG_PLATFORM_COLOR=1" IN_LIST defines)
    set(bitdepth 8)
    list(APPEND defines CONFIG_GRAPHICS_DRAW_FORMAT_8BIT=1 CONFIG_GRAPHICS_UI_ACTION_MENU_FADES=1
      CONFIG_GRAPHICS_UI_ACTION_MENU_GLYPH_GRID=1)
  else()
    set(bitdepth 1)
    list(APPEND defines CONFIG_GRAPHICS_DRAW_FORMAT_1BIT=1)
  endif()
  if("CONFIG_PLATFORM_ROUND=1" IN_LIST defines)
    list(APPEND defines CONFIG_GRAPHICS_DRAW_FORMAT_8BIT_CIRCULAR=1 CONFIG_GRAPHICS_DISPLAY_ROUND=1)
  endif()
  # The graphics subsystem's options, as the application defaults them from its platform
  if(platform MATCHES "^(emery|gabbro)$")
    list(APPEND defines CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_SIZE=128
      CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE=40)
  else()
    list(APPEND defines CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_SIZE=30
      CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE=0)
  endif()
  foreach(pair DISPLAY_WIDTH:DISPLAY_WIDTH DISPLAY_HEIGHT:DISPLAY_HEIGHT
          MAX_FONT_GLYPH_SIZE:TEXT_MAX_GLYPH_SIZE
          ANIMATION_FRAME_INTERVAL_MS:ANIMATION_FRAME_INTERVAL_MS
          ANIMATION_RENDER_INTERVAL_MS:ANIMATION_RENDER_INTERVAL_MS)
    string(REPLACE ":" ";" pair ${pair})
    list(GET pair 0 from)
    list(GET pair 1 to)
    foreach(define ${defines})
      if(define MATCHES "^CONFIG_PLATFORM_${from}=(.*)$")
        list(APPEND defines "CONFIG_GRAPHICS_${to}=${CMAKE_MATCH_1}")
      endif()
    endforeach()
  endforeach()

  # app_manager.c sizes app segments from these; the values are the ones
  # the old sdk_memory_limits.auto.h test override carried.
  list(APPEND defines
    "PLATFORM_NAME=\"${platform}\""
    CONFIG_SCREEN_COLOR_DEPTH_BITS=${bitdepth}
    CONFIG_APP_RAM_2X_SEGMENT_SIZE=23900
    CONFIG_APP_RAM_3X_SEGMENT_SIZE=65536
    CONFIG_APP_RAM_4X_SEGMENT_SIZE=65536
  )
  set(${out_defines} ${defines} PARENT_SCOPE)
  set(${out_bitdepth} ${bitdepth} PARENT_SCOPE)
endfunction()

# Declare a test of the application, built once for each SDK platform in
# PLATFORMS (emery, gabbro, flint), or once for 'default' without: emery,
# told apart so tests can pick the platform-neutral fixtures. A test for a
# named platform is <name>_<platform>; @PLATFORM@ and @BITDEPTH@ in the
# paths of its sources expand to the platform's. The other arguments are
# pbl_unit_test()'s.
function(pebble_unit_test name)
  set(multi MODULES SOURCES DEFINES INCLUDES OVERRIDES LIBS DEPENDS COMPILE_OPTIONS PLATFORMS)
  cmake_parse_arguments(ARG "FUZZ;${PBL_TEST_OPTIONS}" "SOURCE" "${multi}" ${ARGN})
  if(ARG_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "pebble_unit_test(${name}): unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
  endif()

  get_property(broken GLOBAL PROPERTY PBL_TEST_BROKEN)
  if(name IN_LIST broken)
    return()
  endif()

  set(args SOURCE ${name}.c)
  if(ARG_SOURCE)
    set(args SOURCE ${ARG_SOURCE})
  endif()
  foreach(option FUZZ ${PBL_TEST_OPTIONS})
    if(ARG_${option})
      list(APPEND args ${option})
    endif()
  endforeach()
  foreach(field MODULES SOURCES OVERRIDES LIBS DEPENDS COMPILE_OPTIONS)
    list(APPEND args ${field} ${ARG_${field}})
  endforeach()

  if(NOT ARG_PLATFORMS)
    set(ARG_PLATFORMS default)
  endif()
  foreach(platform ${ARG_PLATFORMS})
    if(platform STREQUAL "default")
      set(id ${name})
      set(sdk_platform emery)
      set(platform_default 1)
    elseif(platform IN_LIST PEBBLE_TEST_PLATFORMS)
      set(id ${name}_${platform})
      set(sdk_platform ${platform})
      set(platform_default 0)
    else()
      message(FATAL_ERROR "pebble_unit_test(${name}): unknown platform '${platform}'")
    endif()
    _pebble_test_platform(${sdk_platform} defines bitdepth)
    pbl_unit_test(${id} ${args}
      SUBSTITUTIONS PLATFORM=${sdk_platform} BITDEPTH=${bitdepth}
      DEFINES ${ARG_DEFINES} ${defines} PLATFORM_DEFAULT=${platform_default}
      INCLUDES pebble/tests/unit/support/overrides/default/resources/${sdk_platform}
               ${ARG_INCLUDES}
      LABELS ${platform}
    )
  endforeach()
endfunction()

set(PEBBLE_TEST_PLATFORMS emery gabbro flint)

include(nanopb)
add_subdirectory(${PBL_BASE}/third_party/nanopb ${CMAKE_BINARY_DIR}/third_party/nanopb)
add_subdirectory(${PBL_BASE}/pebble/apps/common/services/protobuf_log/proto
                 ${CMAKE_BINARY_DIR}/pebble/services/protobuf_log/proto)
add_subdirectory(${PBL_BASE}/third_party/libfvad ${CMAKE_BINARY_DIR}/third_party/libfvad)
add_subdirectory(${PBL_BASE}/third_party/speex ${CMAKE_BINARY_DIR}/third_party/speex)
add_subdirectory(${PBL_BASE}/pebble/tools/pdc2png ${CMAKE_BINARY_DIR}/tools/pdc2png)

# The image fixtures. There are a couple of thousand of them, converted
# in batches so that ninja schedules them alongside the compiles instead
# of a single job running a pool of its own against the build's.
set(PBL_TEST_IMAGE_DIR ${CMAKE_BINARY_DIR}/test_images)
# Where a failing render drops what it produced, for the eye to judge.
set(PBL_TEST_FAILED_DIR ${CMAKE_BINARY_DIR}/failed)
file(MAKE_DIRECTORY ${PBL_TEST_FAILED_DIR})
set(pbl_test_images_stamp ${CMAKE_BINARY_DIR}/test_images.stamp)
if(PBL_TEST_IMAGES)
  set(images ${CMAKE_CURRENT_SOURCE_DIR}/support/test_images)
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

set(PBL_TEST_OPTIONS TEST_IMAGES)
set(PBL_TEST_OPTION_TEST_IMAGES_DEFINES
  "TEST_IMAGES_PATH=\"${PBL_TEST_IMAGE_DIR}\""
  "TEST_OUTPUT_PATH=\"${PBL_TEST_FAILED_DIR}\""
  "PBI2PNG_EXE=\"${PBL_BASE}/pebble/tools/pbi2png.py\""
)
# The fixtures are only read when a test runs, so they convert alongside
# the compiles and hold back nothing but the link.
if(PBL_TEST_IMAGES)
  set(PBL_TEST_OPTION_TEST_IMAGES_LINK_DEPENDS ${pbl_test_images_stamp})
endif()
set(PBL_TEST_OPTION_TEST_IMAGES_FIXTURES pbl_test_failed_dir)

include(modules.cmake)

add_subdirectory(applib)
add_subdirectory(apps)
add_subdirectory(core)
add_subdirectory(graphics)
add_subdirectory(pebble_actions)
add_subdirectory(samsa)
add_subdirectory(process_state)
add_subdirectory(services)
add_subdirectory(shell)
add_subdirectory(syscall)
add_subdirectory(system)
add_subdirectory(ui)

pebble_unit_test(test_pebble_asserts
  MODULES rand
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
)

pebble_unit_test(test_codepoint
  SOURCES
    pebble/subsys/graphics/fonts/codepoint.c
)

pebble_unit_test(test_char_iterator
  MODULES text
  SOURCES
    pebble/apps/common/applib/graphics/framebuffer.c
    pebble/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
)

pebble_unit_test(test_word_iterator
  MODULES text
  SOURCES
    pebble/apps/common/applib/graphics/framebuffer.c
    pebble/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
)

pebble_unit_test(test_launcher_app_message
  MODULES rand
  SOURCES
    pebble/apps/common/process_management/launcher_app_message.c
    pebble/apps/common/applib/dict.c
    tests/unit/support/fakes/fake_session.c
)

pebble_unit_test(test_line_layout
  MODULES text
  SOURCES
    pebble/apps/common/applib/graphics/framebuffer.c
    pebble/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
)

pebble_unit_test(test_gentle_wake_ramp
  SOURCES
    pebble/apps/common/services/vibes/gentle_wake_ramp.c
)

pebble_unit_test(test_alarm
  MODULES settings timeline_item time rand
  SOURCES
    pebble/apps/common/services/alarms/alarm.c
    pebble/apps/common/services/alarms/alarm_pin.c
    subsys/cron/cron.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
  DEFINES CAPABILITY_HAS_HEALTH_TRACKING=0
  FUZZ
)

pebble_unit_test(test_alarm_smart
  MODULES settings timeline_item time
  SOURCES
    pebble/apps/common/services/alarms/alarm.c
    pebble/apps/common/services/alarms/alarm_pin.c
    third_party/tinymt/TinyMT/tinymt/tinymt32.c
    subsys/cron/cron.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/tests/unit/support/fakes/fake_clock.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  DEFINES CAPABILITY_HAS_HEALTH_TRACKING=1
)

pebble_unit_test(test_battery_monitor
  SOURCES
    pebble/apps/common/services/battery/voltage/battery_state.c
    pebble/apps/common/services/battery/voltage/battery_curve.c
    pebble/apps/common/services/battery/battery_curve.c
    pebble/apps/common/services/battery/battery_monitor.c
    pebble/tests/unit/support/fakes/fake_battery.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_SERVICE_BATTERY_LOW_POWER_PERCENT=5 CONFIG_SERVICE_BATTERY_CAPACITY_HOURS=144
  FUZZ
)

pebble_unit_test(test_alerts
  MODULES settings
  SOURCES
    pebble/apps/common/services/notifications/alerts_preferences.c
    pebble/apps/common/services/notifications/alerts.c
    pebble/tests/unit/support/fakes/fake_battery.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_tick)

pebble_unit_test(test_heap
  SOURCES
    pebble/apps/common/applib/app_heap_util.c
    kernel/heap.c
)

pebble_unit_test(test_data_logging
  MODULES pfs rand
  SOURCES
    pebble/apps/common/services/data_logging/dls_main.c
    pebble/apps/common/services/data_logging/dls_list.c
    pebble/apps/common/services/data_logging/dls_storage.c
    pebble/apps/common/services/data_logging/dls_endpoint.c
    pebble/apps/common/services/data_logging/dls_syscalls.c
    tests/unit/support/fakes/fake_session.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/applib/data_logging.c
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
  FUZZ
)

pebble_unit_test(test_app_manager
  MODULES rand
  SOURCES
    pebble/apps/common/applib/app_exit_reason.c
    pebble/apps/common/applib/platform.c
    pebble/apps/common/process_management/process_manager.c
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/process_management/app_manager.c
    pebble/apps/common/process_management/pebble_process_md.c
    pebble/apps/common/process_management/process_runtime.c
    pebble/apps/common/process_management/process_regions.c
    kernel/heap.c
    kernel/mpu_region.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_process_manager
  SOURCES
    pebble/apps/common/applib/platform.c
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/process_management/process_manager.c
)

pebble_unit_test(test_app_worker
  SOURCES
    pebble/apps/common/process_management/app_worker.c
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
  FUZZ
)

pebble_unit_test(test_syscall_define
  DEFINES UNITTEST_WITH_SYSCALL_PRIVILEGES=1
)

pebble_unit_test(test_pebble_app_info
  SOURCES
    pebble/apps/common/process_management/pebble_process_info.c
)

pebble_unit_test(test_pebble_process_md
  SOURCES
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/process_management/pebble_process_md.c
  PLATFORMS emery flint gabbro
)

pebble_unit_test(test_phone_formatting
  SOURCES
    pebble/apps/common/popups/phone_formatting.c
)

pebble_unit_test(test_timeline_api
  MODULES settings timeline_item time rand
  SOURCES
    pebble/apps/common/services/blob_db/pin_db.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/apps/common/services/timeline/timeline.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_blob_db.c
)

pebble_unit_test(test_app_run_state
  MODULES rand
  SOURCES
    pebble/apps/common/process_management/app_run_state.c
)

pebble_unit_test(test_app_throttle
  SOURCES
    pebble/apps/common/process_management/app_throttle.c
  DEFINES CONFIG_TASK_WDT_TIMEOUT_MS=5000
)

pebble_unit_test(test_text_layout_8_bit
  SOURCE test_text_layout.c
  MODULES graphics text
  SOURCES
    pebble/apps/common/applib/graphics/8_bit/framebuffer.c
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
  PLATFORMS emery
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
)

pebble_unit_test(test_getting_started_button_combo
  SOURCES
    pebble/apps/prf/recovery_first_use/getting_started_button_combo.c
)

pebble_unit_test(test_qemu_serial
  SOURCES
    pebble/apps/common/debug/qemu/serial_util.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)
