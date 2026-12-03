# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The graphics code ships one implementation per screen colour depth.
if(CONFIG_SCREEN_COLOR_DEPTH_BITS EQUAL 1)
  set(excl 8_bit/**)
else()
  set(excl 1_bit/**)
endif()

if(NOT CONFIG_APP_INSTALL)
  list(APPEND excl
    ui/dialogs/bt_conn_dialog.c
    ui/dialogs/expandable_dialog.c
    ui/option_menu_window.c
    ui/progress_window.c
    ui/selection_layer.c
    ui/date_selection_window.c
    ui/time_selection_window.c
    ui/time_range_selection_window.c
    ui/day_picker.c
    voice
  )
endif()

if(NOT CONFIG_MIC)
  list(APPEND excl voice/voice_window.c)
endif()

list(APPEND excl
  compass_service.c
  compass_service_stub.c
  touch_service.c
  touch_service_stub.c
  ui/window_stack_animation_round.c
)

file(GLOB_RECURSE sources CONFIGURE_DEPENDS *.c)
pbl_filter_sources(sources EXCLUDE ${excl})

# applib_malloc.json describes the size of every applib object handed out
# to apps; the generator turns it into the allocator's tables.
set(applib_malloc_h ${CMAKE_CURRENT_BINARY_DIR}/applib_malloc.auto.h)
set(applib_malloc_c ${CMAKE_CURRENT_BINARY_DIR}/applib_malloc.auto.c)
file(GLOB applib_malloc_templates CONFIGURE_DEPENDS ${PBL_BASE}/tools/applib_malloc*)
set(applib_malloc_args "")
if(CONFIG_ARCH_POSIX)
  list(APPEND applib_malloc_args --no-size-checks)
endif()
add_custom_command(
  OUTPUT ${applib_malloc_h} ${applib_malloc_c}
  COMMAND ${PBL_TOOLCHAIN_ENV} ${PYTHON_EXECUTABLE} ${PBL_BASE}/pebble/tools/cmake/generate.py applib-malloc
          --input ${CMAKE_CURRENT_SOURCE_DIR}/applib_malloc.json
          --header ${applib_malloc_h} --impl ${applib_malloc_c}
          --min-sdk ${PBL_MIN_SDK_VERSION} ${applib_malloc_args}
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/applib_malloc.json ${applib_malloc_templates}
  WORKING_DIRECTORY ${PBL_BASE}
  COMMENT "Generating applib_malloc tables"
  VERBATIM
)
add_custom_target(pbl_applib_malloc DEPENDS ${applib_malloc_h})
add_dependencies(pbl_generated_headers pbl_applib_malloc)

pbl_library()
pbl_library_sources(${sources} ${applib_malloc_c})
pbl_library_sources_ifdef(CONFIG_SENSOR_MAG compass_service.c)
pbl_library_sources_ifndef(CONFIG_SENSOR_MAG compass_service_stub.c)
pbl_library_sources_ifdef(CONFIG_TOUCH touch_service.c)
pbl_library_sources_ifndef(CONFIG_TOUCH touch_service_stub.c)
pbl_library_sources_ifdef(CONFIG_PLATFORM_ROUND ui/window_stack_animation_round.c)
