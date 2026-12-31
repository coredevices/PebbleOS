# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_health_card_view
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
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
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/inverter_layer.c
    pebble/apps/normal/system/health/data.c
    pebble/apps/normal/system/health/progress.c
    pebble/apps/normal/system/health/ui.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/normal/system/health/activity_detail_card.c
    pebble/apps/normal/system/workout/utils.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/apps/normal/system/health/activity_summary_card.c
    pebble/apps/normal/system/health/hr_detail_card.c
    pebble/apps/normal/system/health/hr_chart.c
    pebble/apps/normal/system/health/hr_summary_card.c
    pebble/apps/normal/system/health/sleep_detail_card.c
    pebble/apps/normal/system/health/sleep_summary_card.c
    pebble/apps/normal/system/health/detail_card.c
    pebble/apps/normal/system/health/card_view.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_activity_summary_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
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
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/inverter_layer.c
    pebble/apps/normal/system/health/data.c
    pebble/apps/normal/system/health/progress.c
    pebble/apps/normal/system/health/ui.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/normal/system/health/detail_card.c
    pebble/apps/normal/system/health/activity_detail_card.c
    pebble/apps/normal/system/workout/utils.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/apps/normal/system/health/activity_summary_card.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_sleep_summary_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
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
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/inverter_layer.c
    pebble/apps/normal/system/health/data.c
    pebble/apps/normal/system/health/progress.c
    pebble/apps/normal/system/health/ui.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/normal/system/health/detail_card.c
    pebble/apps/normal/system/health/sleep_detail_card.c
    pebble/apps/normal/system/health/sleep_summary_card.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_hr_summary_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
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
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/inverter_layer.c
    pebble/apps/normal/system/health/data.c
    pebble/apps/normal/system/health/progress.c
    pebble/apps/normal/system/health/ui.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/normal/system/health/detail_card.c
    pebble/apps/normal/system/health/hr_detail_card.c
    pebble/apps/normal/system/health/hr_chart.c
    pebble/apps/normal/system/health/hr_summary_card.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_activity_detail_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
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
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/inverter_layer.c
    pebble/apps/normal/system/health/data.c
    pebble/apps/normal/system/health/progress.c
    pebble/apps/normal/system/health/ui.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/normal/system/health/detail_card.c
    pebble/apps/normal/system/health/activity_detail_card.c
    pebble/apps/normal/system/workout/utils.c
    pebble/tests/unit/support/fakes/fake_workout_service.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_sleep_detail_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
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
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/inverter_layer.c
    pebble/apps/normal/system/health/data.c
    pebble/apps/normal/system/health/progress.c
    pebble/apps/normal/system/health/ui.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/normal/system/health/detail_card.c
    pebble/apps/normal/system/health/sleep_detail_card.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_hr_detail_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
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
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/inverter_layer.c
    pebble/apps/normal/system/health/data.c
    pebble/apps/normal/system/health/progress.c
    pebble/apps/normal/system/health/ui.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/normal/system/health/detail_card.c
    pebble/apps/normal/system/health/hr_detail_card.c
    pebble/apps/normal/system/health/hr_chart.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_detail_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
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
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/inverter_layer.c
    pebble/apps/normal/system/health/data.c
    pebble/apps/normal/system/health/progress.c
    pebble/apps/normal/system/health/ui.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/services/activity/health_util.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/normal/system/health/detail_card.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_hr_chart
  MODULES resources graphics_bitdepth gdraw text_render png time
  SOURCES
    pebble/subsys/graphics/text/resources.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/apps/normal/system/health/hr_chart.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
)
