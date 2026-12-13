# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_workout_summary
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/action_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/status_bar_layer.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/draw/gpath_builder.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/dialogs/dialog.c
    pebble/src/subsys/graphics/ui/dialogs/dialog_private.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/scale_segmented.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/unfold.c
    pebble/src/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/activity/hr_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/apps/system/workout/countdown.c
    pebble/src/apps/system/workout/dialog.c
    pebble/src/apps/system/workout/utils.c
    pebble/src/apps/system/workout/style.c
    pebble/src/apps/system/workout/summary.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

set(workout_active_args
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/action_bar_layer.c
    pebble/src/subsys/graphics/ui/status_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/draw/gpath_builder.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/dialogs/dialog.c
    pebble/src/subsys/graphics/ui/dialogs/dialog_private.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/activity/hr_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/apps/system/workout/data.c
    pebble/src/apps/system/workout/dialog.c
    pebble/src/apps/system/workout/active.c
    pebble/src/apps/system/workout/style.c
    pebble/src/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  TEST_IMAGES
)

# Only emery has a heart rate sensor.
pebble_unit_test(test_workout_active ${workout_active_args}
  PLATFORMS emery
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_SERVICE_HRM CONFIG_ORIENTATION_MANAGER
)

pebble_unit_test(test_workout_active ${workout_active_args}
  PLATFORMS gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
)

pebble_unit_test(test_workout_dialog
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/action_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/status_bar_layer.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/draw/gpath_builder.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/dialogs/dialog.c
    pebble/src/subsys/graphics/ui/dialogs/dialog_private.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/activity/hr_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/apps/system/workout/data.c
    pebble/src/apps/system/workout/dialog.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_workout_utils
  SOURCES
    pebble/src/apps/system/workout/utils.c
)
