# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Renders a PDC into a PNG, which is how the tests' PDC baselines are
# produced. It runs on the host and is built by the unit test build.

file(GLOB pdc2png_sources CONFIGURE_DEPENDS src/*.c)

add_executable(pdc2png
  ${pdc2png_sources}
  ${PBL_BASE}/third_party/upng/upng/upng.c
  ${PBL_BASE}/third_party/uzlib/uzlib/src/tinflate.c
  ${PBL_BASE}/third_party/uzlib/uzlib/src/adler32.c
  ${PBL_BASE}/third_party/uzlib/uzlib/src/crc32.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/8_bit/bitblt_private.c
  ${PBL_BASE}/pebble/apps/common/applib/graphics/8_bit/framebuffer.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/bitblt.c
  ${PBL_BASE}/pebble/apps/common/applib/graphics/framebuffer.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gbitmap.c
  ${PBL_BASE}/pebble/apps/common/applib/graphics/gbitmap_sdk.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gbitmap_png.c
  ${PBL_BASE}/pebble/apps/common/applib/graphics/gbitmap_png_sdk.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gcolor_definitions.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gdraw_command.c
  ${PBL_BASE}/pebble/apps/common/applib/graphics/gdraw_command_sdk.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gdraw_command_frame.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gdraw_command_image.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gdraw_command_list.c
  ${PBL_BASE}/pebble/subsys/graphics/animation/gdraw_command_sequence.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gpath.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/graphics.c
  ${PBL_BASE}/pebble/apps/common/applib/graphics/context_sdk.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/bitmap.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/circle.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/line.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/private.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/private_raw.c
  ${PBL_BASE}/pebble/subsys/graphics/draw/gtypes.c
  ${PBL_BASE}/lib/util/gmtime.c
  ${PBL_BASE}/lib/util/keyed_circular_cache.c
  ${PBL_BASE}/lib/util/math.c
  ${PBL_BASE}/lib/util/platform.c
  ${PBL_BASE}/lib/util/time.c
  ${PBL_BASE}/lib/util/trig.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/app_state.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/pebble_tasks.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/graphics_alloc.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/graphics_resource.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/applib_resource.c
  ${PBL_BASE}/tests/unit/support/stubs/default/heap.c
  ${PBL_BASE}/tests/unit/support/stubs/default/logging.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/app_log.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/process_regions.c
  ${PBL_BASE}/tests/unit/support/stubs/default/pbl_malloc.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/app_malloc.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/resources.c
  ${PBL_BASE}/pebble/tests/unit/support/stubs/default/syscalls.c
)

target_include_directories(pdc2png PRIVATE
  ${PBL_BASE}/pebble/tests/unit/support/stubs
  ${PBL_BASE}/tests/unit/support/stubs
  ${PBL_BASE}/pebble/tests/unit/graphics
  ${PBL_BASE}/third_party/upng
  ${PBL_BASE}/third_party/upng/upng
  ${PBL_BASE}/third_party/uzlib/uzlib/src
  ${PBL_BASE}/pebble/tests/unit/support/overrides/default
  ${PBL_BASE}/tests/unit/support/overrides/default
  ${PBL_BASE}/include
  ${PBL_BASE}/kernel/arch/posix/include
  ${PBL_BASE}/subsys
  ${PBL_BASE}/pebble/include
)

# pdc2png resolves pbi2png against its own directory, so it gets a copy.
add_custom_command(TARGET pdc2png POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${PBL_BASE}/pebble/tools/pbi2png.py $<TARGET_FILE_DIR:pdc2png>/pbi2png.py
  VERBATIM)

target_compile_definitions(pdc2png PRIVATE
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
  CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_SIZE=128
  CONFIG_GRAPHICS_TEXT_GLYPH_CACHE_BITMAP_SIZE=40
  CONFIG_GRAPHICS_DISPLAY_WIDTH=144
  CONFIG_GRAPHICS_DISPLAY_HEIGHT=168
  CONFIG_GRAPHICS_TEXT_MAX_GLYPH_SIZE=512
  CONFIG_GRAPHICS_ANIMATION_FRAME_INTERVAL_MS=33
  CONFIG_GRAPHICS_ANIMATION_RENDER_INTERVAL_MS=33
  CONFIG_PLATFORM_MAX_FONT_GLYPH_SIZE=512
  CONFIG_BOARD_OBELIX=1
  CONFIG_PLATFORM_EMERY=1
  CONFIG_KERNEL_THREAD_TLS_SLOTS=2
  "PBI2PNG_EXE=\"pbi2png.py\""
  "UPNG_CONFIG_FILE=\"upng_config.h\""
  UZLIB_CONF_PARANOID_CHECKS=1
  UZLIB_CONF_LENGTHS_IN_STATE=1
)
