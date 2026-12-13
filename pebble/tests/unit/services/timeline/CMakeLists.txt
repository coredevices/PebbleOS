# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_reminders
  MODULES settings timeline_item time rand
  SOURCES
    pebble/src/services/blob_db/timeline_item_storage.c
    pebble/src/services/blob_db/reminder_db.c
    pebble/src/services/timeline/reminders.c
)

pebble_unit_test(test_calendar
  MODULES timeline_item time
  SOURCES
    pebble/src/services/blob_db/pin_db.c
    pebble/src/services/blob_db/timeline_item_storage.c
    pebble/src/services/timeline/calendar.c
    pebble/src/services/timeline/event.c
    pebble/src/services/timeline/timeline.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
)

pebble_unit_test(test_timeline_peek_event
  MODULES timeline_item time
  SOURCES
    pebble/src/services/blob_db/pin_db.c
    pebble/src/services/blob_db/timeline_item_storage.c
    pebble/src/services/timeline/event.c
    pebble/src/services/timeline/peek.c
    pebble/src/services/timeline/timeline.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
)

pebble_unit_test(test_attribute
  SOURCES
    pebble/src/services/timeline/attribute.c
    pebble/src/services/timeline/attribute_group.c
    pebble/src/services/timeline/attributes_actions.c
)

pebble_unit_test(test_timeline_model
  MODULES settings timeline_item time rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/src/services/blob_db/timeline_item_storage.c
    pebble/src/services/timeline/timeline.c
    pebble/src/services/blob_db/pin_db.c
    pebble/src/apps/system/timeline/model.c
)

pebble_unit_test(test_timeline_resources
  SOURCES
    pebble/src/process_management/pebble_process_info.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
)

pebble_unit_test(test_alarm_layout
  SOURCES
    pebble/src/services/alarms/alarm.c
    pebble/src/services/timeline/alarm_layout.c
    pebble/src/services/timeline/attribute.c
    kernel/timezone.c
    pebble/src/services/clock/time.c
  PLATFORMS emery gabbro
  DEFINES CAPABILITY_HAS_HEALTH_TRACKING=0
)

pebble_unit_test(test_timeline_layouts
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/status_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/timeline/text_node.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/src/apps/system/timeline/pin_window.c
    pebble/src/popups/timeline/timeline_item_layer.c
    pebble/src/services/timeline/alarm_layout.c
    pebble/src/services/timeline/attribute.c
    pebble/src/services/timeline/calendar_layout.c
    pebble/src/services/timeline/calendar_layout_resources.c
    pebble/src/services/timeline/generic_layout.c
    pebble/src/services/timeline/layout_layer.c
    pebble/src/services/timeline/layout_node.c
    pebble/src/services/timeline/sports_layout.c
    pebble/src/services/timeline/timeline_layout.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/src/services/timeline/weather_layout.c
    pebble/src/services/weather/weather_types.c
    pebble/src/shell/system_theme.c
    pebble/src/shell/system_theme_style.c
    pebble/tests/unit/support/stubs/stubs_clock.c
    pebble/tests/unit/support/stubs/stubs_timeline_layout.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_swap_layer_touch
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer_manager.c
    pebble/src/subsys/graphics/ui/recognizer/tap.c
    pebble/src/subsys/graphics/ui/recognizer/pan.c
    pebble/src/subsys/graphics/ui/recognizer/swipe.c
    pebble/src/applib/ui/recognizer/velocity.c
    pebble/src/subsys/graphics/ui/recognizer/touch_nav.c
    pebble/src/services/timeline/swap_layer.c
    pebble/tests/unit/support/fakes/fake_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)
