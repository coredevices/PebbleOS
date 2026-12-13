# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_kickstart
  MODULES resources graphics_bitdepth text_render png time
  SOURCES
    pebble/src/subsys/graphics/animation/gbitmap_sequence.c
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/applib/graphics/gdraw_command_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/src/subsys/graphics/draw/gpath.c
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/resources.c
    pebble/src/subsys/graphics/ui/status_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/applib/ui/layer_sdk.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/draw/gpath_builder.c
    pebble/src/subsys/graphics/animation/interpolate.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/text_layer.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/src/apps/watch/kickstart/kickstart.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)
