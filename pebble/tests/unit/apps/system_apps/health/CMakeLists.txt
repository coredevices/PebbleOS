# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_health_card_view
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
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
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/health/data.c
    pebble/src/apps/system/health/progress.c
    pebble/src/apps/system/health/ui.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/apps/system/health/activity_detail_card.c
    pebble/src/apps/system/health/activity_summary_card.c
    pebble/src/apps/system/health/hr_detail_card.c
    pebble/src/apps/system/health/hr_chart.c
    pebble/src/apps/system/health/hr_summary_card.c
    pebble/src/apps/system/health/sleep_detail_card.c
    pebble/src/apps/system/health/sleep_summary_card.c
    pebble/src/apps/system/health/detail_card.c
    pebble/src/apps/system/health/card_view.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_activity_summary_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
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
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/health/data.c
    pebble/src/apps/system/health/progress.c
    pebble/src/apps/system/health/ui.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/apps/system/health/detail_card.c
    pebble/src/apps/system/health/activity_detail_card.c
    pebble/src/apps/system/health/activity_summary_card.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_sleep_summary_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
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
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/health/data.c
    pebble/src/apps/system/health/progress.c
    pebble/src/apps/system/health/ui.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/apps/system/health/detail_card.c
    pebble/src/apps/system/health/sleep_detail_card.c
    pebble/src/apps/system/health/sleep_summary_card.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_hr_summary_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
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
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/health/data.c
    pebble/src/apps/system/health/progress.c
    pebble/src/apps/system/health/ui.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/apps/system/health/detail_card.c
    pebble/src/apps/system/health/hr_detail_card.c
    pebble/src/apps/system/health/hr_chart.c
    pebble/src/apps/system/health/hr_summary_card.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_activity_detail_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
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
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/health/data.c
    pebble/src/apps/system/health/progress.c
    pebble/src/apps/system/health/ui.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/apps/system/health/detail_card.c
    pebble/src/apps/system/health/activity_detail_card.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_sleep_detail_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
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
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/health/data.c
    pebble/src/apps/system/health/progress.c
    pebble/src/apps/system/health/ui.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/apps/system/health/detail_card.c
    pebble/src/apps/system/health/sleep_detail_card.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_hr_detail_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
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
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/health/data.c
    pebble/src/apps/system/health/progress.c
    pebble/src/apps/system/health/ui.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/apps/system/health/detail_card.c
    pebble/src/apps/system/health/hr_detail_card.c
    pebble/src/apps/system/health/hr_chart.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_detail_card
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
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
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/health/data.c
    pebble/src/apps/system/health/progress.c
    pebble/src/apps/system/health/ui.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/services/activity/health_util.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/src/apps/system/health/detail_card.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_health_hr_chart
  MODULES resources graphics_bitdepth gdraw text_render png time
  SOURCES
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
    pebble/src/apps/system/health/hr_chart.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
)
