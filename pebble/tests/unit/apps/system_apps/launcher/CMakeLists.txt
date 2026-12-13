# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_launcher_menu_layer
  MODULES resources graphics_bitdepth gdraw png text menu_layer
  SOURCES
    pebble/src/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/src/subsys/graphics/text/text_render.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/animation/animation_timing.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    subsys/logging/hexdump.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/src/applib/template_string.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/shell/system_theme_style.c
    pebble/src/apps/system/launcher/default/app_glance.c
    pebble/src/apps/system/launcher/default/app_glance_alarms.c
    pebble/src/apps/system/launcher/default/app_glance_generic.c
    pebble/src/apps/system/launcher/default/app_glance_music.c
    pebble/src/apps/system/launcher/default/app_glance_notifications.c
    pebble/src/apps/system/launcher/default/app_glance_private.c
    pebble/src/apps/system/launcher/default/app_glance_service.c
    pebble/src/apps/system/launcher/default/app_glance_settings.c
    pebble/src/apps/system/launcher/default/app_glance_structured.c
    pebble/src/apps/system/launcher/default/app_glance_watchfaces.c
    pebble/src/apps/system/launcher/default/app_glance_weather.c
    pebble/src/apps/system/launcher/default/app_glance_workout.c
    pebble/src/apps/system/launcher/default/menu_layer.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/tests/unit/support/fakes/fake_round_display.c
    pebble/src/services/app_glances/app_glance_service.c
    pebble/src/services/blob_db/app_glance_db.c
    pebble/src/services/timeline/attribute.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fakes/fake_settings.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_app_menu_data_source.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/src/services/clock/time.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)
