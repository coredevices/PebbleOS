# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Groups of sources tests pull in with pebble_unit_test(... MODULES ...).

pbl_test_module(time
  SOURCES
    kernel/timezone.c
    pebble/src/services/clock/time.c
)

pbl_test_module(rand
  SOURCES
    pebble/src/core/rand.c
    third_party/tinymt/TinyMT/tinymt/tinymt32.c
)

pbl_test_module(resources
  REQUIRES pfs
  SOURCES
    pebble/src/resource/resource.c
    pebble/src/resource/resource_storage.c
    pebble/src/resource/resource_storage_builtin.c
    pebble/src/resource/resource_storage_file.c
    pebble/src/resource/resource_storage_flash.c
    pebble/src/services/process_management/app_file.c
    drivers/flash/crc.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
    pebble/tests/unit/support/fixtures/resources/pfs_resource_table.c
)

pbl_test_module(gtypes
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/src/subsys/graphics/draw/gcolor_definitions.c
)

pbl_test_module(graphics
  REQUIRES gtypes
  SOURCES
    pebble/src/subsys/graphics/draw/graphics.c
    pebble/src/applib/graphics/context_sdk.c
    pebble/src/subsys/graphics/draw/private.c
    pebble/src/subsys/graphics/draw/private_raw.c
    pebble/src/subsys/graphics/draw/circle.c
    pebble/src/subsys/graphics/draw/line.c
    pebble/src/subsys/graphics/draw/bitblt.c
    pebble/src/applib/graphics/framebuffer.c
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
    pebble/src/applib/graphics/app.c
)

pbl_test_module(graphics_bitdepth
  REQUIRES graphics
  SOURCES
    pebble/src/subsys/graphics/draw/bitmap.c
    pebble/src/subsys/graphics/draw/@BITDEPTH@_bit/bitblt_private.c
    pebble/src/applib/graphics/@BITDEPTH@_bit/framebuffer.c
    pebble/tests/unit/support/fakes/fake_display.c
)

pbl_test_module(png
  SOURCES
    pebble/src/subsys/graphics/draw/gbitmap_png.c
    pebble/src/applib/graphics/gbitmap_png_sdk.c
    third_party/upng/upng/upng.c
    third_party/uzlib/uzlib/src/tinflate.c
    third_party/uzlib/uzlib/src/adler32.c
    third_party/uzlib/uzlib/src/crc32.c
)

pbl_test_module(text
  SOURCES
    pebble/src/subsys/graphics/fonts/codepoint.c
    pebble/src/subsys/graphics/text/layout.c
    pebble/src/applib/graphics/text_sdk.c
)

pbl_test_module(text_render
  REQUIRES text
  SOURCES
    pebble/src/subsys/graphics/text/render.c
    pebble/src/subsys/graphics/text/perimeter.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fakes/fake_round_display.c
)

pbl_test_module(gdraw
  SOURCES
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/applib/graphics/gdraw_command_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/src/applib/graphics/gdraw_command_sequence_sdk.c
    pebble/src/subsys/graphics/animation/gbitmap_sequence.c
    pebble/src/subsys/graphics/draw/gpath.c
    pebble/src/ui/kino/reel.c
    pebble/src/ui/kino/reel_gbitmap.c
    pebble/src/ui/kino/reel_gbitmap_sequence.c
    pebble/src/ui/kino/reel_pdci.c
    pebble/src/ui/kino/reel_pdcs.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
)

pbl_test_module(timeline_item
  SOURCES
    pebble/src/services/timeline/item.c
    pebble/src/services/timeline/attribute_group.c
    pebble/src/services/timeline/attributes_actions.c
    pebble/src/services/timeline/attribute.c
)

pbl_test_module(menu_layer
  SOURCES
    pebble/src/subsys/graphics/ui/menu_layer.c
    pebble/src/subsys/graphics/ui/scroll_layer.c
    pebble/src/subsys/graphics/ui/inverter_layer.c
)

pbl_test_module(text_layer
  SOURCES
    pebble/src/subsys/graphics/ui/text_layer.c
    pebble/src/applib/ui/text_layer_sdk.c
    pebble/src/subsys/graphics/ui/text_layer_flow.c
)
