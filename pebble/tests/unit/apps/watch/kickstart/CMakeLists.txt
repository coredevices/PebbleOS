# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_kickstart
  MODULES resources graphics_bitdepth text_render png time
  SOURCES
    pebble/applib/graphics/gbitmap_sequence.c
    pebble/applib/graphics/gdraw_command.c
    pebble/applib/graphics/gdraw_command_frame.c
    pebble/applib/graphics/gdraw_command_image.c
    pebble/applib/graphics/gdraw_command_list.c
    pebble/applib/graphics/gdraw_command_sequence.c
    pebble/applib/graphics/gpath.c
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/status_bar_layer.c
    pebble/applib/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/graphics/gpath_builder.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/text_layer.c
    pebble/applib/ui/window.c
    pebble/apps/system/timeline/text_node.c
    pebble/services/activity/health_util.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/apps/watch/kickstart/kickstart.c
    pebble/applib/pbl_std/strftime.c
    pebble/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)
