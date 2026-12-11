# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_weather_app_layout
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/resources.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/apps/system/timeline/text_node.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/src/subsys/graphics/animation/interpolate.c
    pebble/src/ui/kino/layer.c
    pebble/src/ui/kino/player.c
    pebble/src/ui/kino/reel_custom.c
    pebble/src/ui/kino/reel/transform.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/subsys/graphics/ui/scroll_layer.c
    pebble/src/subsys/graphics/ui/inverter_layer.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/bitmap_layer.c
    pebble/src/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/src/apps/system/weather/weather_app_layout.c
    pebble/src/apps/system/weather/weather_math.c
    pebble/src/apps/system/weather/weather_sun.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/src/apps/system/weather/weather_types.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/src/services/clock/time.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_weather_math
  MODULES gtypes time
  SOURCES
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
    pebble/src/subsys/graphics/animation/interpolate.c
    pebble/src/apps/system/weather/weather_math.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)
