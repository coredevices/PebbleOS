# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_reminders
  MODULES settings timeline_item time rand
  SOURCES
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/apps/common/services/blob_db/reminder_db.c
    pebble/apps/common/services/timeline/reminders.c
)

pebble_unit_test(test_calendar
  MODULES timeline_item time
  SOURCES
    pebble/apps/common/services/blob_db/pin_db.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/apps/common/services/timeline/calendar.c
    pebble/apps/common/services/timeline/event.c
    pebble/apps/common/services/timeline/timeline.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
)

pebble_unit_test(test_timeline_peek_event
  MODULES timeline_item time
  SOURCES
    pebble/apps/common/services/blob_db/pin_db.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/apps/common/services/timeline/event.c
    pebble/apps/common/services/timeline/peek.c
    pebble/apps/common/services/timeline/timeline.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_settings.c
)

pebble_unit_test(test_attribute
  SOURCES
    pebble/apps/common/services/timeline/attribute.c
    pebble/apps/common/services/timeline/attribute_group.c
    pebble/apps/common/services/timeline/attributes_actions.c
)

pebble_unit_test(test_timeline_model
  MODULES settings timeline_item time rand
  SOURCES
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/apps/common/services/blob_db/timeline_item_storage.c
    pebble/apps/common/services/timeline/timeline.c
    pebble/apps/common/services/blob_db/pin_db.c
    pebble/apps/normal/system/timeline/model.c
)

pebble_unit_test(test_timeline_resources
  SOURCES
    pebble/apps/common/process_management/pebble_process_info.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
  FUZZ
)

pebble_unit_test(test_alarm_layout
  SOURCES
    pebble/apps/common/services/alarms/alarm.c
    pebble/apps/common/services/timeline/alarm_layout.c
    pebble/apps/common/services/timeline/attribute.c
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
    pebble/tests/unit/support/fakes/fake_wire.c
  PLATFORMS emery gabbro
  DEFINES CAPABILITY_HAS_HEALTH_TRACKING=0
)

pebble_unit_test(test_timeline_layouts
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/text_node.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/apps/normal/system/timeline/pin_window.c
    pebble/apps/common/popups/timeline/timeline_item_layer.c
    pebble/apps/common/services/timeline/alarm_layout.c
    pebble/apps/common/services/timeline/attribute.c
    pebble/apps/common/services/timeline/calendar_layout.c
    pebble/apps/common/services/timeline/calendar_layout_resources.c
    pebble/apps/common/services/timeline/generic_layout.c
    pebble/apps/common/services/timeline/layout_layer.c
    pebble/apps/common/services/timeline/layout_node.c
    pebble/apps/common/services/timeline/sports_layout.c
    pebble/apps/common/services/timeline/timeline_layout.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/services/timeline/weather_layout.c
    pebble/apps/common/services/weather/weather_types.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/stubs/stubs_clock.c
    pebble/tests/unit/support/stubs/stubs_timeline_layout.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_swap_layer_touch
  MODULES gtypes
  SOURCES
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/subsys/graphics/ui/recognizer/touch_nav.c
    pebble/apps/common/services/timeline/swap_layer.c
    pebble/tests/unit/support/fakes/fake_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)
