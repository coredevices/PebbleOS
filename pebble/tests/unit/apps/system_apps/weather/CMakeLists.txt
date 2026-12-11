# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_weather_app_layout
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/apps/system/timeline/text_node.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/kino/kino_layer.c
    pebble/applib/ui/kino/kino_player.c
    pebble/applib/ui/kino/kino_reel_custom.c
    pebble/applib/ui/kino/kino_reel/transform.c
    pebble/applib/ui/window.c
    pebble/applib/ui/scroll_layer.c
    pebble/applib/ui/inverter_layer.c
    pebble/applib/ui/content_indicator.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/bitmap_layer.c
    pebble/applib/graphics/gdraw_command_transforms.c
    pebble/apps/system/weather/weather_app_layout.c
    pebble/apps/system/weather/weather_math.c
    pebble/apps/system/weather/weather_sun.c
    pebble/services/timeline/timeline_resources.c
    pebble/apps/system/weather/weather_types.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/applib/pbl_std/strftime.c
    pebble/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/services/clock/time.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_weather_math
  MODULES gtypes time
  SOURCES
    pebble/applib/graphics/gdraw_command.c
    pebble/applib/graphics/gdraw_command_frame.c
    pebble/applib/graphics/gdraw_command_image.c
    pebble/applib/graphics/gdraw_command_list.c
    pebble/applib/graphics/gdraw_command_sequence.c
    pebble/applib/graphics/gbitmap.c
    pebble/applib/pbl_std/strftime.c
    pebble/applib/pbl_std/timelocal.c
    pebble/applib/ui/animation_interpolate.c
    pebble/apps/system/weather/weather_math.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)
