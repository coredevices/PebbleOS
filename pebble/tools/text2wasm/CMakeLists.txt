# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.21)
project(pebble-text2wasm LANGUAGES C)

if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "Configure with emcmake cmake to select the Emscripten toolchain")
endif()
find_package(Git REQUIRED)
get_filename_component(PEBBLEOS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(DIST "${CMAKE_CURRENT_BINARY_DIR}/dist")
set(OVERRIDES "${CMAKE_CURRENT_BINARY_DIR}/overrides")
file(MAKE_DIRECTORY "${DIST}" "${OVERRIDES}/core" "${OVERRIDES}/resource")

# The browser does not use events; its time ABI differs from the watch's.
set(EVENTS_HEADER "${PEBBLEOS_ROOT}/pebble/include/pebble/core/events.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${EVENTS_HEADER}")
file(READ "${EVENTS_HEADER}" events)
string(REPLACE "#if __SIZEOF_POINTER__ == 4"
  "#if __SIZEOF_POINTER__ == 4 && !defined(__EMSCRIPTEN__)" events "${events}")
file(CONFIGURE OUTPUT "${OVERRIDES}/core/events.h" CONTENT "${events}" @ONLY)
file(CONFIGURE OUTPUT "${OVERRIDES}/resource/resource_ids.auto.h"
  CONTENT "#pragma once\n#define RESOURCE_ID_FONT_FALLBACK_INTERNAL 0xffffffff\n" @ONLY)

add_executable(pebble_renderer
  renderer.c
  "${PEBBLEOS_ROOT}/pebble/src/applib/graphics/8_bit/framebuffer.c"
  "${PEBBLEOS_ROOT}/pebble/src/applib/graphics/framebuffer.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/gcolor_definitions.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/gtypes.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/gbitmap.c"
  "${PEBBLEOS_ROOT}/pebble/src/applib/graphics/gbitmap_sdk.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/graphics.c"
  "${PEBBLEOS_ROOT}/pebble/src/applib/graphics/context_sdk.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/bitmap.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/gtransform.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/bitblt.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/text/render.c"
  "${PEBBLEOS_ROOT}/lib/util/utf8_string.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/text/layout.c"
  "${PEBBLEOS_ROOT}/lib/util/bidi.c"
  "${PEBBLEOS_ROOT}/lib/util/arabic_shaping.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/text/perimeter.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/text/resources.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/private.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/private_raw.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/circle.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/draw/line.c"
  "${PEBBLEOS_ROOT}/pebble/src/subsys/graphics/fonts/codepoint.c"
  "${PEBBLEOS_ROOT}/lib/util/keyed_circular_cache.c"
  "${PEBBLEOS_ROOT}/lib/util/math.c"
  "${PEBBLEOS_ROOT}/lib/util/trig.c"
  "${PEBBLEOS_ROOT}/lib/util/iterator.c"
  "${PEBBLEOS_ROOT}/lib/util/utf8.c"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs/default/app_state.c"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs/default/applib_resource.c"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs/default/compiled_with_legacy2_sdk.c"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs/default/graphics_alloc.c"
  "${PEBBLEOS_ROOT}/tests/unit/support/stubs/default/heap.c"
  "${PEBBLEOS_ROOT}/tests/unit/support/stubs/default/logging.c"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs/default/app_log.c"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs/default/process_regions.c"
  "${PEBBLEOS_ROOT}/tests/unit/support/stubs/default/pbl_malloc.c"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs/default/app_malloc.c"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs/default/pebble_tasks.c"
)
set_target_properties(pebble_renderer PROPERTIES
  OUTPUT_NAME renderer
  SUFFIX .js
  RUNTIME_OUTPUT_DIRECTORY "${DIST}"
)
target_include_directories(pebble_renderer PRIVATE
  "${OVERRIDES}"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/overrides/default"
  "${PEBBLEOS_ROOT}/tests/unit/support/overrides/default"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/stubs"
  "${PEBBLEOS_ROOT}/tests/unit/support/stubs"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/fakes"
  "${PEBBLEOS_ROOT}/tests/unit/support/fakes"
  "${PEBBLEOS_ROOT}/tests/unit/support/includes"
  "${PEBBLEOS_ROOT}/pebble/tests/unit"
  "${PEBBLEOS_ROOT}/tests/unit"
  "${PEBBLEOS_ROOT}/include"
  "${PEBBLEOS_ROOT}/include/pbl"
  "${PEBBLEOS_ROOT}/kernel/arch/posix/include"
  "${PEBBLEOS_ROOT}/subsys"
  "${PEBBLEOS_ROOT}/pebble/include"
  "${PEBBLEOS_ROOT}/third_party/upng/upng"
  "${PEBBLEOS_ROOT}/pebble/tests/unit/support/fixtures"
)
target_compile_definitions(pebble_renderer PRIVATE
  UNITTEST
  CONFIG_SCREEN_COLOR_DEPTH_BITS=8
  CONFIG_PLATFORM_COLOR=1
  CONFIG_GRAPHICS_DRAW_FORMAT_8BIT=1
  CONFIG_PLATFORM_DISPLAY_WIDTH=144
  CONFIG_PLATFORM_DISPLAY_HEIGHT=168
  CONFIG_GRAPHICS=1
  CONFIG_GRAPHICS_DRAW=1
  CONFIG_GRAPHICS_FONTS=1
  CONFIG_GRAPHICS_TEXT=1
  CONFIG_GRAPHICS_ANIMATION=1
  CONFIG_GRAPHICS_UI=1
  CONFIG_GRAPHICS_TEXT_EXTRA_FONTS=4
  CONFIG_GRAPHICS_DISPLAY_WIDTH=144
  CONFIG_GRAPHICS_DISPLAY_HEIGHT=168
  CONFIG_GRAPHICS_TEXT_MAX_GLYPH_SIZE=512
  CONFIG_GRAPHICS_ANIMATION_FRAME_INTERVAL_MS=33
  CONFIG_GRAPHICS_ANIMATION_RENDER_INTERVAL_MS=33
  CONFIG_BOARD_OBELIX=1
  CONFIG_PLATFORM_EMERY=1
  CONFIG_KERNEL_NUM_PRIORITIES=5
  CONFIG_KERNEL_THREAD_TLS_SLOTS=2
  CONFIG_KERNEL_STACK_ALIGN=8
  CONFIG_KERNEL_TICK_HZ=1024
)
target_compile_options(pebble_renderer PRIVATE
  -O2
)
target_link_options(pebble_renderer PRIVATE
  -O2
  -Wl,--error-limit=0
  -sSINGLE_FILE=1
  -sMODULARIZE=1
  -sEXPORT_NAME=createPebbleRenderer
  -sALLOW_MEMORY_GROWTH=1
  "-sEXPORTED_FUNCTIONS=['_render','_malloc','_free']"
  "-sEXPORTED_RUNTIME_METHODS=['ccall','HEAPU8']"
)

set(font_outputs)
foreach(directory normal common)
  file(GLOB fonts CONFIGURE_DEPENDS "${PEBBLEOS_ROOT}/resources/${directory}/base/pbf/GOTHIC*.pbf")
  foreach(font IN LISTS fonts)
    get_filename_component(name "${font}" NAME)
    set(output "${DIST}/${name}")
    add_custom_command(OUTPUT "${output}"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${font}" "${output}"
      DEPENDS "${font}"
      VERBATIM)
    list(APPEND font_outputs "${output}")
  endforeach()
endforeach()

add_custom_target(text2wasm ALL
  COMMAND ${CMAKE_COMMAND}
    "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
    "-DPEBBLEOS_ROOT=${PEBBLEOS_ROOT}"
    "-DOUTPUT=${DIST}/revision.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/WriteRevision.cmake"
  DEPENDS pebble_renderer ${font_outputs}
  BYPRODUCTS "${DIST}/revision.txt"
  VERBATIM)
