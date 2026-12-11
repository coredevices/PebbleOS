# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Groups of sources tests pull in with pebble_unit_test(... MODULES ...).

pbl_test_module(time
  SOURCES
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
)

pbl_test_module(rand
  SOURCES
    pebble/apps/common/core/rand.c
    ${PBL_MODULES_DIR}/tinymt/tinymt/tinymt32.c
)

pbl_test_module(resources
  REQUIRES pfs
  SOURCES
    pebble/apps/common/resource/resource.c
    pebble/apps/common/resource/resource_storage.c
    pebble/apps/common/resource/resource_storage_builtin.c
    pebble/apps/common/resource/resource_storage_file.c
    pebble/apps/common/resource/resource_storage_flash.c
    pebble/apps/common/services/process_management/app_file.c
    drivers/flash/crc.c
    pebble/tests/unit/support/fixtures/resources/builtin_resources.auto.c
    pebble/tests/unit/support/fixtures/resources/pfs_resource_table.c
)

pbl_test_module(gtypes
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/draw/gcolor_definitions.c
)

pbl_test_module(graphics
  REQUIRES gtypes
  SOURCES
    pebble/subsys/graphics/draw/graphics.c
    pebble/apps/common/applib/graphics/context_sdk.c
    pebble/subsys/graphics/draw/private.c
    pebble/subsys/graphics/draw/private_raw.c
    pebble/subsys/graphics/draw/circle.c
    pebble/subsys/graphics/draw/line.c
    pebble/subsys/graphics/draw/bitblt.c
    pebble/apps/common/applib/graphics/framebuffer.c
    pebble/subsys/graphics/draw/gbitmap.c
    pebble/apps/common/applib/graphics/gbitmap_sdk.c
    pebble/apps/common/applib/graphics/app.c
)

pbl_test_module(graphics_bitdepth
  REQUIRES graphics
  SOURCES
    pebble/subsys/graphics/draw/bitmap.c
    pebble/subsys/graphics/draw/@BITDEPTH@_bit/bitblt_private.c
    pebble/apps/common/applib/graphics/@BITDEPTH@_bit/framebuffer.c
    pebble/tests/unit/support/fakes/fake_display.c
)

pbl_test_module(png
  SOURCES
    pebble/subsys/graphics/draw/gbitmap_png.c
    pebble/apps/common/applib/graphics/gbitmap_png_sdk.c
    ${PBL_MODULES_DIR}/upng/upng.c
    ${PBL_MODULES_DIR}/uzlib/src/tinflate.c
    ${PBL_MODULES_DIR}/uzlib/src/adler32.c
    ${PBL_MODULES_DIR}/uzlib/src/crc32.c
)

pbl_test_module(text
  SOURCES
    pebble/subsys/graphics/fonts/codepoint.c
    pebble/subsys/graphics/text/layout.c
    pebble/apps/common/applib/graphics/text_sdk.c
)

pbl_test_module(text_render
  REQUIRES text
  SOURCES
    pebble/subsys/graphics/text/render.c
    pebble/subsys/graphics/text/perimeter.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fakes/fake_round_display.c
)

pbl_test_module(gdraw
  SOURCES
    pebble/subsys/graphics/draw/gdraw_command.c
    pebble/apps/common/applib/graphics/gdraw_command_sdk.c
    pebble/subsys/graphics/draw/gdraw_command_frame.c
    pebble/subsys/graphics/draw/gdraw_command_image.c
    pebble/subsys/graphics/draw/gdraw_command_list.c
    pebble/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/apps/common/applib/graphics/gdraw_command_sequence_sdk.c
    pebble/subsys/graphics/animation/gbitmap_sequence.c
    pebble/subsys/graphics/draw/gpath.c
    pebble/apps/common/ui/kino/reel.c
    pebble/apps/common/ui/kino/reel_gbitmap.c
    pebble/apps/common/ui/kino/reel_gbitmap_sequence.c
    pebble/apps/common/ui/kino/reel_pdci.c
    pebble/apps/common/ui/kino/reel_pdcs.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
)

pbl_test_module(timeline_item
  SOURCES
    pebble/apps/common/services/timeline/item.c
    pebble/apps/common/services/timeline/attribute_group.c
    pebble/apps/common/services/timeline/attributes_actions.c
    pebble/apps/common/services/timeline/attribute.c
)

pbl_test_module(menu_layer
  SOURCES
    pebble/subsys/graphics/ui/menu_layer.c
    pebble/subsys/graphics/ui/scroll_layer.c
    pebble/subsys/graphics/ui/inverter_layer.c
)

pbl_test_module(text_layer
  SOURCES
    pebble/subsys/graphics/ui/text_layer.c
    pebble/apps/common/applib/ui/text_layer_sdk.c
    pebble/subsys/graphics/ui/text_layer_flow.c
)
