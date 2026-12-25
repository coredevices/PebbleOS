# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_workout_summary
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/apps/common/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/activity/hr_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/apps/normal/system/workout/countdown.c
    pebble/apps/normal/system/workout/dialog.c
    pebble/apps/normal/system/workout/utils.c
    pebble/apps/normal/system/workout/style.c
    pebble/apps/common/ui/action_button.c
    pebble/apps/normal/system/workout/summary.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

set(workout_active_args
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/apps/common/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/activity/hr_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/apps/normal/system/workout/data.c
    pebble/apps/normal/system/workout/dialog.c
    pebble/apps/normal/system/workout/active.c
    pebble/apps/normal/system/workout/utils.c
    pebble/apps/normal/system/workout/style.c
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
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
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/apps/common/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/activity/hr_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/apps/normal/system/workout/data.c
    pebble/apps/normal/system/workout/dialog.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_workout_utils
  SOURCES
    pebble/apps/normal/system/workout/utils.c
)
