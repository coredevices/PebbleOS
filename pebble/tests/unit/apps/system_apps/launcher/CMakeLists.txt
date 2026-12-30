# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_launcher_menu_layer
  MODULES resources graphics_bitdepth gdraw png text menu_layer
  SOURCES
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/text/render.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/animation/timing.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    subsys/logging/hexdump.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/applib/template_string.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/apps/normal/system/launcher/default/app_glance.c
    pebble/apps/normal/system/launcher/default/app_glance_alarms.c
    pebble/apps/normal/system/launcher/default/app_glance_generic.c
    pebble/apps/normal/system/launcher/default/app_glance_music.c
    pebble/apps/normal/system/launcher/default/app_glance_notifications.c
    pebble/apps/normal/system/launcher/default/app_glance_private.c
    pebble/apps/normal/system/launcher/default/app_glance_service.c
    pebble/apps/normal/system/launcher/default/app_glance_settings.c
    pebble/apps/normal/system/launcher/default/app_glance_structured.c
    pebble/apps/normal/system/launcher/default/app_glance_watchfaces.c
    pebble/apps/normal/system/launcher/default/app_glance_weather.c
    pebble/apps/normal/system/launcher/default/app_glance_workout.c
    pebble/apps/normal/system/workout/utils.c
    pebble/apps/normal/system/launcher/default/menu_layer.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/tests/unit/support/fakes/fake_round_display.c
    pebble/apps/common/services/app_glances/app_glance_service.c
    pebble/apps/common/services/blob_db/app_glance_db.c
    pebble/apps/common/services/timeline/attribute.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fakes/fake_settings.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_app_menu_data_source.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_app_glance_notifications
  MODULES timeline_item time
  SOURCES
    pebble/apps/normal/system/launcher/default/app_glance_notifications.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_wire.c
  OVERRIDES applib_malloc
)
