# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The bit-depth-agnostic tests are written once and compiled for the
# display depth, with ${BIT_DEPTH_NAME} standing in for it in both the
# fixture paths and the suite names.
set(BIT_DEPTH_NAME 8bit)

set(graphics_sources
  pebble/src/applib/graphics/@BITDEPTH@_bit/framebuffer.c
  pebble/src/applib/graphics/framebuffer.c
  pebble/src/subsys/graphics/draw/gbitmap.c
  pebble/src/applib/graphics/gbitmap_sdk.c
  pebble/src/subsys/graphics/draw/gcolor_definitions.c
  pebble/src/subsys/graphics/draw/gtypes.c
  pebble/src/subsys/graphics/draw/graphics.c
  pebble/src/applib/graphics/graphics_sdk.c
  pebble/src/subsys/graphics/draw/graphics_bitmap.c
  pebble/src/subsys/graphics/draw/gtransform.c
  pebble/src/subsys/graphics/draw/bitblt.c
  pebble/src/subsys/graphics/draw/@BITDEPTH@_bit/bitblt_private.c
  pebble/src/subsys/graphics/ui/layer.c
  pebble/src/subsys/graphics/ui/bitmap_layer.c
  pebble/tests/unit/support/fakes/fake_display.c
  pebble/tests/unit/support/fakes/fake_gbitmap_png.c
  pebble/src/subsys/graphics/draw/graphics_private.c
  pebble/src/subsys/graphics/draw/graphics_private_raw.c
  pebble/src/subsys/graphics/draw/graphics_circle.c
  pebble/src/subsys/graphics/draw/graphics_line.c
  pebble/src/subsys/graphics/draw/gpath.c
)

set(graphics_templated_tests
  test_framebuffer
  test_graphics_draw_pixel
  test_graphics_draw_stroke
  test_graphics_draw_rect
  test_graphics_fill_rect
  test_graphics_draw_circle
  test_graphics_stroke_circle
  test_graphics_fill_circle
  test_graphics_draw_round_rect
  test_graphics_gpath
  test_graphics_gtransform
  test_graphics_context
  test_blending
  test_graphics_draw_stroke_precise
)

foreach(depth_platform 8bit:emery 1bit:flint)
  string(REPLACE ":" ";" depth_platform ${depth_platform})
  list(GET depth_platform 0 BIT_DEPTH_NAME)
  list(GET depth_platform 1 platform)
  foreach(test ${graphics_templated_tests})
    configure_file(${test}.template.c ${CMAKE_CURRENT_BINARY_DIR}/${test}_${BIT_DEPTH_NAME}.c)
    pebble_unit_test(${test}_${BIT_DEPTH_NAME}
      SOURCE ${CMAKE_CURRENT_BINARY_DIR}/${test}_${BIT_DEPTH_NAME}.c
      SOURCES ${graphics_sources}
      PLATFORMS ${platform}
      INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
      TEST_IMAGES
    )
  endforeach()
endforeach()
set(BIT_DEPTH_NAME 8bit)

set(graphics_draw_text_sources
  pebble/src/applib/graphics/8_bit/framebuffer.c
  pebble/src/applib/graphics/framebuffer.c
  pebble/src/subsys/graphics/draw/gcolor_definitions.c
  pebble/src/subsys/graphics/draw/gtypes.c
  pebble/src/subsys/graphics/draw/gbitmap.c
  pebble/src/applib/graphics/gbitmap_sdk.c
  pebble/src/subsys/graphics/draw/graphics.c
  pebble/src/applib/graphics/graphics_sdk.c
  pebble/src/subsys/graphics/draw/gtransform.c
  pebble/src/subsys/graphics/draw/bitblt.c
  pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
  pebble/src/subsys/graphics/ui/layer.c
  pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
  pebble/tests/unit/support/fakes/fake_gbitmap_png.c
  pebble/tests/unit/support/fakes/fake_display.c
  pebble/src/subsys/graphics/text/text_render.c
  pebble/src/subsys/graphics/text/text_layout.c
  pebble/src/subsys/graphics/text/perimeter.c
  pebble/src/subsys/graphics/text/text_resources.c
  subsys/logging/hexdump.c
  pebble/src/subsys/graphics/fonts/codepoint.c
  pebble/src/resource/resource.c
  pebble/src/resource/resource_storage.c
  pebble/src/resource/resource_storage_builtin.c
  pebble/src/resource/resource_storage_file.c
  pebble/src/resource/resource_storage_flash.c
  subsys/fs/pfs/flash_translation.c
  subsys/fs/pfs/pfs.c
  subsys/fs/fs.c
  subsys/fs/pfs/pfs_fs.c
  tests/unit/support/fakes/fake_pfs.c
  pebble/src/services/process_management/app_file.c
  drivers/flash/crc.c
  pebble/tests/unit/support/fakes/fake_fonts.c
  tests/unit/support/fakes/fake_rtc.c
  pebble/tests/unit/support/fakes/fake_tz_storage.c
  tests/unit/support/fakes/fake_spi_flash.c
  pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
  pebble/tests/unit/support/fixtures/resources/pfs_resource_table.c
  pebble/src/subsys/graphics/draw/graphics_private.c
  pebble/src/subsys/graphics/draw/graphics_private_raw.c
  pebble/src/subsys/graphics/draw/graphics_circle.c
  pebble/src/subsys/graphics/draw/graphics_line.c
)

configure_file(test_graphics_draw_text.template.c
               ${CMAKE_CURRENT_BINARY_DIR}/test_graphics_draw_text_${BIT_DEPTH_NAME}.c)
pebble_unit_test(test_graphics_draw_text_${BIT_DEPTH_NAME}
  SOURCE ${CMAKE_CURRENT_BINARY_DIR}/test_graphics_draw_text_${BIT_DEPTH_NAME}.c
  SOURCES ${graphics_draw_text_sources}
  PLATFORMS emery
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
  TEST_IMAGES
)

pebble_unit_test(test_graphics_draw_bitmap
  MODULES graphics png
  SOURCES
    pebble/src/subsys/graphics/draw/@BITDEPTH@_bit/bitblt_private.c
    pebble/src/applib/graphics/@BITDEPTH@_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/graphics_bitmap.c
    pebble/src/subsys/graphics/ui/bitmap_layer.c
    pebble/src/subsys/graphics/ui/layer.c
  PLATFORMS emery flint
  TEST_IMAGES
)

pebble_unit_test(test_graphics_draw_text_flow
  MODULES resources graphics text_render
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_display.c
    pebble/src/subsys/graphics/text/text_resources.c
    subsys/logging/hexdump.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  PLATFORMS gabbro
  TEST_IMAGES
)

pebble_unit_test(test_graphics_colors
  MODULES gtypes
)

pebble_unit_test(test_gtypes
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
  PLATFORMS emery gabbro
)

pebble_unit_test(test_graphics_circle
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/src/subsys/graphics/draw/graphics_circle.c
)

pebble_unit_test(test_gbitmap_data_row_info
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
)

pebble_unit_test(test_gbitmap_resource_validation
  SOURCES
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
)

pebble_unit_test(test_gbitmap_formats
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
    pebble/tests/unit/support/fakes/fake_round_display.c
  PLATFORMS emery gabbro
)

pebble_unit_test(test_gbitmap_processor
  MODULES gtypes
  SOURCES
    pebble/src/applib/graphics/framebuffer.c
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/graphics.c
    pebble/src/applib/graphics/graphics_sdk.c
    pebble/src/subsys/graphics/draw/graphics_bitmap.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
    pebble/tests/unit/support/stubs/stubs_bitblt.c
)

pebble_unit_test(test_graphics_blending
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
    pebble/src/subsys/graphics/draw/graphics.c
    pebble/src/applib/graphics/graphics_sdk.c
    pebble/src/subsys/graphics/draw/graphics_private.c
    pebble/src/subsys/graphics/draw/graphics_private_raw.c
    pebble/src/subsys/graphics/draw/bitblt.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
  PLATFORMS emery
)

pebble_unit_test(test_gdraw_command
  SOURCES
    pebble/src/subsys/graphics/draw/gcolor_definitions.c
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/applib/graphics/gdraw_command_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
)

pebble_unit_test(test_gdraw_command_sequence
  SOURCES
    pebble/src/subsys/graphics/draw/gcolor_definitions.c
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/applib/graphics/gdraw_command_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
    pebble/src/subsys/graphics/animation/gdraw_command_sequence.c
)

pebble_unit_test(test_gdraw_command_resources
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/applib/graphics/gdraw_command_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
  TEST_IMAGES
)

pebble_unit_test(test_gdraw_command_transforms
  MODULES graphics
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/gpath.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/animation/animation_timing.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/graphics/weather_app_resources.c
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/applib/graphics/gdraw_command_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/animation/gdraw_command_transforms.c
  TEST_IMAGES
)

pebble_unit_test(test_pdc
  MODULES graphics png
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
  TEST_IMAGES
)

pebble_unit_test(test_png
  MODULES graphics png
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
  TEST_IMAGES
)

pebble_unit_test(test_gbitmap_sequence
  MODULES graphics png
  SOURCES
    pebble/src/subsys/graphics/animation/gbitmap_sequence.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/tests/unit/support/fakes/fake_round_display.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
  PLATFORMS gabbro
  TEST_IMAGES
)

pebble_unit_test(test_pbi
  MODULES graphics
  SOURCES
    third_party/upng/upng/upng.c
    third_party/uzlib/uzlib/src/tinflate.c
    third_party/uzlib/uzlib/src/adler32.c
    third_party/uzlib/uzlib/src/crc32.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
  TEST_IMAGES
)

pebble_unit_test(test_palettized_conversion
  MODULES graphics png
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
  TEST_IMAGES
)

pebble_unit_test(test_graphics_text_node
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/tests/unit/support/stubs/stubs_text_layout.c
)

pebble_unit_test(test_perimeter
  SOURCES
    pebble/src/subsys/graphics/text/perimeter.c
    pebble/src/subsys/graphics/draw/gtypes.c
  PLATFORMS emery gabbro
  TEST_IMAGES
)

pebble_unit_test(test_bitblt_palette_1bit
  MODULES graphics png
  SOURCES
    pebble/src/applib/graphics/@BITDEPTH@_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/@BITDEPTH@_bit/bitblt_private.c
  PLATFORMS flint
  TEST_IMAGES
)

pebble_unit_test(test_framebuffer_bounds
  MODULES graphics png
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/tests/unit/support/fakes/fake_round_display.c
  PLATFORMS emery gabbro
  TEST_IMAGES
)

pebble_unit_test(test_framebuffer_legacy
  MODULES graphics png
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/tests/unit/support/fakes/fake_round_display.c
  PLATFORMS gabbro
  TEST_IMAGES
)

pebble_unit_test(test_graphics_draw_core
  MODULES graphics
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
  PLATFORMS emery
  TEST_IMAGES
)

pebble_unit_test(test_graphics_draw_implementation
  MODULES graphics
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
  TEST_IMAGES
)

pebble_unit_test(test_bitblt
  MODULES graphics
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/src/subsys/graphics/draw/graphics_bitmap.c
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_display.c
  TEST_IMAGES
)

pebble_unit_test(test_bitblt_palette
  MODULES graphics
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/src/subsys/graphics/draw/graphics_bitmap.c
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_display.c
  TEST_IMAGES
)

# Skipped for now; see pbl_test_broken() in tests/unit/CMakeLists.txt.
pebble_unit_test(test_graphics_draw_line
  MODULES graphics
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/applib/graphics/@BITDEPTH@_bit/framebuffer.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/draw/@BITDEPTH@_bit/bitblt_private.c
  PLATFORMS emery gabbro
  TEST_IMAGES
)

# Skipped for now; see pbl_test_broken() in tests/unit/CMakeLists.txt.
pebble_unit_test(test_graphics_draw_rotated_bitmap
  MODULES graphics
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/src/applib/graphics/@BITDEPTH@_bit/framebuffer.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/draw/@BITDEPTH@_bit/bitblt_private.c
    pebble/src/subsys/graphics/draw/graphics_bitmap.c
  PLATFORMS emery gabbro
  TEST_IMAGES
)

pebble_unit_test(test_raw_image)

pebble_unit_test(test_graphics_fast_paths
  MODULES graphics
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/fakes/fake_round_display.c
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/src/subsys/graphics/draw/graphics_bitmap.c
  PLATFORMS emery gabbro
  TEST_IMAGES
)
