# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Groups of sources tests pull in with pebble_unit_test(... MODULES ...).

pbl_test_module(time
  SOURCES
    kernel/timezone.c
    pebble/services/clock/time.c
)

pbl_test_module(rand
  SOURCES
    pebble/kernel/rand.c
    ${PBL_MODULES_DIR}/tinymt/tinymt/tinymt32.c
)

pbl_test_module(resources
  REQUIRES pfs
  SOURCES
    pebble/resource/resource.c
    pebble/resource/resource_storage.c
    pebble/resource/resource_storage_builtin.c
    pebble/resource/resource_storage_file.c
    pebble/resource/resource_storage_flash.c
    pebble/services/process_management/app_file.c
    drivers/flash/crc.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
    pebble/tests/unit/support/fixtures/resources/pfs_resource_table.c
)

pbl_test_module(gtypes
  SOURCES
    pebble/applib/graphics/gtypes.c
    pebble/applib/graphics/gcolor_definitions.c
)

pbl_test_module(graphics
  REQUIRES gtypes
  SOURCES
    pebble/applib/graphics/graphics.c
    pebble/applib/graphics/graphics_private.c
    pebble/applib/graphics/graphics_private_raw.c
    pebble/applib/graphics/graphics_circle.c
    pebble/applib/graphics/graphics_line.c
    pebble/applib/graphics/bitblt.c
    pebble/applib/graphics/framebuffer.c
    pebble/applib/graphics/gbitmap.c
)

pbl_test_module(graphics_bitdepth
  REQUIRES graphics
  SOURCES
    pebble/applib/graphics/graphics_bitmap.c
    pebble/applib/graphics/@BITDEPTH@_bit/bitblt_private.c
    pebble/applib/graphics/@BITDEPTH@_bit/framebuffer.c
    pebble/tests/unit/support/fakes/fake_display.c
)

pbl_test_module(png
  SOURCES
    pebble/applib/graphics/gbitmap_png.c
    ${PBL_MODULES_DIR}/upng/upng.c
    ${PBL_MODULES_DIR}/uzlib/src/tinflate.c
    ${PBL_MODULES_DIR}/uzlib/src/adler32.c
    ${PBL_MODULES_DIR}/uzlib/src/crc32.c
)

pbl_test_module(text
  SOURCES
    pebble/applib/fonts/codepoint.c
    pebble/applib/graphics/text_layout.c
)

pbl_test_module(text_render
  REQUIRES text
  SOURCES
    pebble/applib/graphics/text_render.c
    pebble/applib/graphics/perimeter.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fakes/fake_round_display.c
)

pbl_test_module(gdraw
  SOURCES
    pebble/applib/graphics/gdraw_command.c
    pebble/applib/graphics/gdraw_command_frame.c
    pebble/applib/graphics/gdraw_command_image.c
    pebble/applib/graphics/gdraw_command_list.c
    pebble/applib/graphics/gdraw_command_sequence.c
    pebble/applib/graphics/gbitmap_sequence.c
    pebble/applib/graphics/gpath.c
    pebble/applib/ui/kino/kino_reel.c
    pebble/applib/ui/kino/kino_reel_gbitmap.c
    pebble/applib/ui/kino/kino_reel_gbitmap_sequence.c
    pebble/applib/ui/kino/kino_reel_pdci.c
    pebble/applib/ui/kino/kino_reel_pdcs.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
)

pbl_test_module(timeline_item
  SOURCES
    pebble/services/timeline/item.c
    pebble/services/timeline/attribute_group.c
    pebble/services/timeline/attributes_actions.c
    pebble/services/timeline/attribute.c
)

pbl_test_module(menu_layer
  SOURCES
    pebble/applib/ui/menu_layer.c
    pebble/applib/ui/scroll_layer.c
    pebble/applib/ui/inverter_layer.c
)

pbl_test_module(text_layer
  SOURCES
    pebble/applib/ui/text_layer.c
    pebble/applib/ui/text_layer_flow.c
)
