# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/src/subsys/graphics/draw/graphics_private_raw.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/subsys/graphics/ui/layer.c
  DEFINES CONFIG_TOUCH
  PLATFORMS emery gabbro
)

pebble_unit_test(test_action_bar_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/src/subsys/graphics/draw/gcolor_definitions.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/action_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
  PLATFORMS emery gabbro
  DEFINES CONFIG_ORIENTATION_MANAGER
)

pebble_unit_test(test_layer_rect
  SOURCES
    pebble/src/subsys/graphics/draw/graphics_private_raw.c
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/subsys/graphics/ui/layer.c
)

pebble_unit_test(test_scroll_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/scroll_layer.c
)

pebble_unit_test(test_scroll_layer_touch
  MODULES gtypes
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/animation/animation_timing.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/scroll_layer.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer_manager.c
    pebble/src/subsys/graphics/ui/recognizer/pan.c
    pebble/src/subsys/graphics/ui/recognizer/swipe.c
    pebble/src/applib/ui/recognizer/velocity.c
    pebble/src/subsys/graphics/ui/recognizer/tap.c
    pebble/src/subsys/graphics/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_status_bar_layer
  MODULES graphics text
  SOURCES
    pebble/src/applib/graphics/8_bit/framebuffer.c
    pebble/src/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/src/subsys/graphics/text/text_render.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/status_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    kernel/timezone.c
    pebble/src/services/clock/time.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES FONT_KEY_GOTHIC_14="RESOURCE_ID_GOTHIC_14"
)

pebble_unit_test(test_animation
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/animation/animation.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/animation/animation_timing.c
    pebble/src/subsys/graphics/animation/property_animation.c
    pebble/src/applib/legacy2/ui/animation_legacy2.c
    pebble/src/applib/legacy2/ui/property_animation_legacy2.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/src/services/animation_service/service.c
)

pebble_unit_test(test_animation_interpolate
  SOURCES
    pebble/src/subsys/graphics/animation/animation_interpolate.c
)

pebble_unit_test(test_animation_timing
  SOURCES
    pebble/src/subsys/graphics/animation/animation_timing.c
)

pebble_unit_test(test_kino_reel
  MODULES png gtypes
  SOURCES
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/kino/kino_reel.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_pdci.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_pdcs.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_gbitmap.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_gbitmap_sequence.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
    pebble/src/subsys/graphics/animation/gbitmap_sequence.c
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/applib/graphics/gdraw_command_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
    pebble/src/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  TEST_IMAGES
)

pebble_unit_test(test_kino_player
  MODULES png gtypes
  SOURCES
    pebble/src/subsys/graphics/draw/gbitmap.c
    pebble/src/applib/graphics/gbitmap_sdk.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_pdci.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_pdcs.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_gbitmap.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_gbitmap_sequence.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/animation/gbitmap_sequence.c
    pebble/src/subsys/graphics/draw/gdraw_command.c
    pebble/src/applib/graphics/gdraw_command_sdk.c
    pebble/src/subsys/graphics/draw/gdraw_command_list.c
    pebble/src/subsys/graphics/draw/gdraw_command_image.c
    pebble/src/subsys/graphics/draw/gdraw_command_frame.c
    pebble/src/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  TEST_IMAGES
)

pebble_unit_test(test_window_stack
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/ui/app_window_stack.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/subsys/graphics/ui/window_manager.c
    pebble/src/subsys/graphics/ui/window_stack.c
    pebble/src/ui/modals/modal_manager.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_events.c
)

pebble_unit_test(test_modal_touch_nav
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/ui/app_window_stack.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/subsys/graphics/ui/window_manager.c
    pebble/src/subsys/graphics/ui/window_stack.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer_manager.c
    pebble/src/subsys/graphics/ui/recognizer/tap.c
    pebble/src/subsys/graphics/ui/recognizer/pan.c
    pebble/src/subsys/graphics/ui/recognizer/swipe.c
    pebble/src/applib/ui/recognizer/velocity.c
    pebble/src/subsys/graphics/ui/recognizer/touch_nav.c
    pebble/src/ui/modals/modal_manager.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_content_indicator
  SOURCES
    pebble/src/subsys/graphics/draw/gtypes.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/content_indicator.c
)

pebble_unit_test(test_menu_layer
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/scroll_layer.c
    pebble/src/subsys/graphics/ui/menu_layer.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/animation/animation_timing.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer_manager.c
    pebble/src/subsys/graphics/ui/recognizer/pan.c
    pebble/src/subsys/graphics/ui/recognizer/swipe.c
    pebble/src/applib/ui/recognizer/velocity.c
    pebble/src/subsys/graphics/ui/recognizer/tap.c
    pebble/src/subsys/graphics/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_action_menu_layer
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/ui/action_menu_layer.c
    pebble/src/subsys/graphics/ui/action_menu_theme.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/scroll_layer.c
    pebble/src/subsys/graphics/ui/menu_layer.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/animation/animation_timing.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer.c
    pebble/src/subsys/graphics/ui/recognizer/recognizer_manager.c
    pebble/src/subsys/graphics/ui/recognizer/pan.c
    pebble/src/subsys/graphics/ui/recognizer/swipe.c
    pebble/src/applib/ui/recognizer/velocity.c
    pebble/src/subsys/graphics/ui/recognizer/tap.c
    pebble/src/subsys/graphics/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
  PLATFORMS emery gabbro
)

pebble_unit_test(test_menu_text_scroll
  SOURCES
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_menu_layer_system_cells
  MODULES resources graphics_bitdepth gdraw text_render png
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/shell/system_theme.c
    pebble/src/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_action_menu_window
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/ui/action_menu_hierarchy.c
    pebble/src/subsys/graphics/ui/action_menu_layer.c
    pebble/src/subsys/graphics/ui/action_menu_theme.c
    pebble/src/subsys/graphics/ui/action_menu_window.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/crumbs_layer.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/tests/unit/support/fakes/fake_firmware_emoji_resources.c
    pebble/src/shell/system_theme.c
    pebble/src/shell/system_theme_style.c
    pebble/src/subsys/graphics/ui/shadows.c
  DEFINES "FIRMWARE_EMOJI_DIR=\"${PBL_BASE}/pebble/resources/normal/base/pbf\""
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_notification_window
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/preferred_durations.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/ui/action_button.c
    pebble/src/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/animation/animation_timing.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/scale_segmented.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/unfold.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/scroll_layer.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/status_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/timeline/peek_layer.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/popups/notifications/notification_window.c
    pebble/src/popups/notifications/notifications_presented_list.c
    pebble/src/services/notifications/notification_image.c
    pebble/src/services/timeline/attribute.c
    pebble/src/services/timeline/layout_layer.c
    pebble/src/services/timeline/layout_node.c
    pebble/src/services/timeline/notification_layout.c
    pebble/src/services/timeline/swap_layer.c
    pebble/src/services/timeline/timeline_layout.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/src/shell/system_theme.c
    pebble/src/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/stubs/stubs_clock.c
    kernel/timezone.c
    pebble/src/services/clock/time.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_NOTIFICATION_IMAGE_RECENTS=0
  TEST_IMAGES
)

pebble_unit_test(test_simple_dialog
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer text_layer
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
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/ui/dialogs/simple_dialog.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/dialogs/dialog.c
    pebble/src/subsys/graphics/ui/dialogs/dialog_private.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/content_indicator.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_emoji_fonts
  MODULES resources graphics_bitdepth gdraw png text
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/perimeter.c
    pebble/src/subsys/graphics/text/text_render.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_round_display.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/tests/unit/support/fakes/fake_fonts.c
  TEST_IMAGES
)

pebble_unit_test(test_emoji_glyphs
  MODULES resources graphics_bitdepth gdraw png text
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/perimeter.c
    pebble/src/subsys/graphics/text/text_render.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/tests/unit/support/fakes/fake_round_display.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES "FIRMWARE_EMOJI_DIR=\"${PBL_BASE}/pebble/resources/normal/base/pbf\""
  TEST_IMAGES
)

pebble_unit_test(test_expandable_dialog
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer text_layer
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
    pebble/src/subsys/graphics/ui/action_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/dialogs/dialog.c
    pebble/src/subsys/graphics/ui/dialogs/dialog_private.c
    pebble/src/subsys/graphics/ui/dialogs/expandable_dialog.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel/transform.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/window.c
  PLATFORMS gabbro
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_actionable_dialog
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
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
    pebble/src/subsys/graphics/ui/action_bar_layer.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/dialogs/actionable_dialog.c
    pebble/src/subsys/graphics/ui/dialogs/dialog.c
    pebble/src/subsys/graphics/ui/dialogs/dialog_private.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/kino/kino_reel_custom.c
    pebble/src/subsys/graphics/ui/window.c
  PLATFORMS gabbro
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_text_layer
  MODULES gtypes
  SOURCES
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/text_layer.c
)

pebble_unit_test(test_selection_windows
  MODULES resources graphics_bitdepth gdraw text_render png
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/ui/date_time_selection_window_private.c
    pebble/src/subsys/graphics/ui/selection_layer.c
    pebble/src/subsys/graphics/ui/text_layer.c
    pebble/src/subsys/graphics/ui/time_range_selection_window.c
    pebble/src/subsys/graphics/ui/time_selection_window.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/shell/system_theme.c
    pebble/src/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/src/services/clock/time.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_text_layer_flow
  MODULES gtypes text_layer
  SOURCES
    pebble/src/subsys/graphics/ui/layer.c
)

pebble_unit_test(test_jumboji
  SOURCES
    pebble/src/subsys/graphics/fonts/codepoint.c
    pebble/src/services/timeline/notification_layout.c
)

pebble_unit_test(test_timeline_peek
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/kino/kino_layer.c
    pebble/src/subsys/graphics/ui/kino/kino_player.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/apps/system/timeline/text_node.c
    pebble/src/popups/timeline/peek.c
    pebble/src/services/timeline/generic_layout.c
    pebble/src/services/timeline/layout_layer.c
    pebble/src/services/timeline/layout_node.c
    pebble/src/services/timeline/timeline_layout.c
    pebble/src/services/timeline/timeline_resources.c
    pebble/src/shell/system_theme.c
    pebble/src/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/stubs/stubs_clock.c
    pebble/tests/unit/support/stubs/stubs_timeline_layout.c
    pebble/tests/unit/support/stubs/stubs_timeline_peek.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_option_menu_window
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer
  SOURCES
    pebble/src/subsys/graphics/draw/gtransform.c
    pebble/src/subsys/graphics/text/text_resources.c
    pebble/src/subsys/graphics/ui/layer.c
    pebble/src/subsys/graphics/ui/menu_layer_system_cells.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/src/subsys/graphics/animation/animation_interpolate.c
    pebble/src/subsys/graphics/ui/content_indicator.c
    pebble/src/subsys/graphics/ui/menu_text_scroll.c
    pebble/src/subsys/graphics/ui/option_menu_window.c
    pebble/src/applib/ui/ui_metrics.c
    pebble/src/subsys/graphics/ui/shadows.c
    pebble/src/subsys/graphics/ui/status_bar_layer.c
    pebble/src/subsys/graphics/ui/window.c
    pebble/src/shell/system_theme.c
    pebble/src/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/src/applib/pbl_std/strftime.c
    pebble/src/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/src/services/clock/time.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

add_subdirectory(recognizer)
