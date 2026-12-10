# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_clar_test(test_layer
  SOURCES
    pebble/applib/graphics/gtypes.c
    pebble/applib/graphics/graphics_private_raw.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/applib/ui/layer.c
  DEFINES CONFIG_TOUCH
  PLATFORMS emery gabbro
)

pebble_clar_test(test_action_bar_layer
  SOURCES
    pebble/applib/graphics/gtypes.c
    pebble/applib/graphics/gcolor_definitions.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/action_bar_layer.c
  PLATFORMS emery gabbro
  DEFINES CONFIG_ORIENTATION_MANAGER
)

pebble_clar_test(test_layer_rect
  SOURCES
    pebble/applib/graphics/graphics_private_raw.c
    pebble/applib/graphics/gtypes.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/applib/ui/layer.c
)

pebble_clar_test(test_scroll_layer
  SOURCES
    pebble/applib/graphics/gtypes.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/scroll_layer.c
)

pebble_clar_test(test_scroll_layer_touch
  MODULES gtypes
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/animation_timing.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/scroll_layer.c
    pebble/applib/ui/recognizer/recognizer.c
    pebble/applib/ui/recognizer/recognizer_manager.c
    pebble/applib/ui/recognizer/pan.c
    pebble/applib/ui/recognizer/swipe.c
    pebble/applib/ui/recognizer/tap.c
    pebble/applib/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
)

pebble_clar_test(test_status_bar_layer
  MODULES graphics text
  SOURCES
    pebble/applib/graphics/8_bit/framebuffer.c
    pebble/applib/graphics/8_bit/bitblt_private.c
    pebble/applib/graphics/text_render.c
    pebble/applib/graphics/text_resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/status_bar_layer.c
    kernel/timezone.c
    pebble/services/clock/time.c
    pebble/applib/pbl_std/strftime.c
    pebble/applib/pbl_std/timelocal.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES FONT_KEY_GOTHIC_14="RESOURCE_ID_GOTHIC_14"
)

pebble_clar_test(test_animation
  MODULES gtypes
  SOURCES
    pebble/applib/ui/animation.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/animation_timing.c
    pebble/applib/ui/property_animation.c
    pebble/applib/legacy2/ui/animation_legacy2.c
    pebble/applib/legacy2/ui/property_animation_legacy2.c
    pebble/applib/ui/layer.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/services/animation_service/service.c
  DEFINES DUMA_DISABLED
)

pebble_clar_test(test_animation_interpolate
  SOURCES
    pebble/applib/ui/animation_interpolate.c
)

pebble_clar_test(test_animation_timing
  SOURCES
    pebble/applib/ui/animation_timing.c
)

pebble_clar_test(test_kino_reel
  MODULES png gtypes
  SOURCES
    pebble/applib/ui/layer.c
    pebble/applib/ui/kino/kino_reel.c
    pebble/applib/ui/kino/kino_reel_pdci.c
    pebble/applib/ui/kino/kino_reel_pdcs.c
    pebble/applib/ui/kino/kino_reel_gbitmap.c
    pebble/applib/ui/kino/kino_reel_gbitmap_sequence.c
    pebble/applib/ui/kino/kino_reel_custom.c
    pebble/applib/graphics/gbitmap.c
    pebble/applib/graphics/gbitmap_sequence.c
    pebble/applib/graphics/gdraw_command.c
    pebble/applib/graphics/gdraw_command_list.c
    pebble/applib/graphics/gdraw_command_image.c
    pebble/applib/graphics/gdraw_command_frame.c
    pebble/applib/graphics/gdraw_command_sequence.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  TEST_IMAGES
)

pebble_clar_test(test_kino_player
  MODULES png gtypes
  SOURCES
    pebble/applib/graphics/gbitmap.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/kino/kino_player.c
    pebble/applib/ui/kino/kino_reel.c
    pebble/applib/ui/kino/kino_reel_pdci.c
    pebble/applib/ui/kino/kino_reel_pdcs.c
    pebble/applib/ui/kino/kino_reel_gbitmap.c
    pebble/applib/ui/kino/kino_reel_gbitmap_sequence.c
    pebble/applib/ui/kino/kino_reel_custom.c
    pebble/applib/graphics/gbitmap_sequence.c
    pebble/applib/graphics/gdraw_command.c
    pebble/applib/graphics/gdraw_command_list.c
    pebble/applib/graphics/gdraw_command_image.c
    pebble/applib/graphics/gdraw_command_frame.c
    pebble/applib/graphics/gdraw_command_sequence.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  TEST_IMAGES
)

pebble_clar_test(test_window_stack
  MODULES gtypes
  SOURCES
    pebble/applib/ui/app_window_stack.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/window.c
    pebble/applib/ui/window_manager.c
    pebble/applib/ui/window_stack.c
    pebble/kernel/ui/modals/modal_manager.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_events.c
)

pebble_clar_test(test_modal_touch_nav
  MODULES gtypes
  SOURCES
    pebble/applib/ui/app_window_stack.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/window.c
    pebble/applib/ui/window_manager.c
    pebble/applib/ui/window_stack.c
    pebble/applib/ui/recognizer/recognizer.c
    pebble/applib/ui/recognizer/recognizer_manager.c
    pebble/applib/ui/recognizer/tap.c
    pebble/applib/ui/recognizer/pan.c
    pebble/applib/ui/recognizer/swipe.c
    pebble/applib/ui/recognizer/touch_nav.c
    pebble/kernel/ui/modals/modal_manager.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_events.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)

pebble_clar_test(test_content_indicator
  SOURCES
    pebble/applib/graphics/gtypes.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/content_indicator.c
)

pebble_clar_test(test_menu_layer
  MODULES gtypes
  SOURCES
    pebble/applib/ui/layer.c
    pebble/applib/ui/scroll_layer.c
    pebble/applib/ui/menu_layer.c
    pebble/applib/ui/menu_text_scroll.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/animation_timing.c
    pebble/applib/ui/recognizer/recognizer.c
    pebble/applib/ui/recognizer/recognizer_manager.c
    pebble/applib/ui/recognizer/pan.c
    pebble/applib/ui/recognizer/swipe.c
    pebble/applib/ui/recognizer/tap.c
    pebble/applib/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
)

pebble_clar_test(test_action_menu_layer
  MODULES gtypes
  SOURCES
    pebble/applib/ui/action_menu_layer.c
    pebble/applib/ui/action_menu_theme.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/scroll_layer.c
    pebble/applib/ui/menu_layer.c
    pebble/applib/ui/menu_text_scroll.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/animation_timing.c
    pebble/applib/ui/recognizer/recognizer.c
    pebble/applib/ui/recognizer/recognizer_manager.c
    pebble/applib/ui/recognizer/pan.c
    pebble/applib/ui/recognizer/swipe.c
    pebble/applib/ui/recognizer/tap.c
    pebble/applib/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
  PLATFORMS emery gabbro
)

pebble_clar_test(test_menu_text_scroll
  SOURCES
    pebble/applib/ui/menu_text_scroll.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_clar_test(test_menu_layer_system_cells
  MODULES resources graphics_bitdepth gdraw text_render png
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    pebble/applib/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/shell/system_theme.c
    pebble/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_clar_test(test_action_menu_window
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/ui/action_menu_hierarchy.c
    pebble/applib/ui/action_menu_layer.c
    pebble/applib/ui/action_menu_theme.c
    pebble/applib/ui/action_menu_window.c
    pebble/applib/ui/crumbs_layer.c
    pebble/applib/ui/window.c
    pebble/applib/ui/menu_text_scroll.c
    pebble/applib/ui/content_indicator.c
    pebble/tests/unit/support/fakes/fake_firmware_emoji_resources.c
    pebble/shell/system_theme.c
    pebble/shell/system_theme_style.c
    pebble/applib/ui/shadows.c
  DEFINES "FIRMWARE_EMOJI_DIR=\"${PBL_BASE}/pebble/resources/normal/base/pbf\""
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_clar_test(test_notification_window
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    pebble/applib/ui/menu_text_scroll.c
    pebble/applib/ui/preferred_durations.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/ui/action_button.c
    pebble/applib/graphics/gdraw_command_transforms.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/animation_timing.c
    pebble/applib/ui/kino/kino_layer.c
    pebble/applib/ui/kino/kino_player.c
    pebble/applib/ui/kino/kino_reel/scale_segmented.c
    pebble/applib/ui/kino/kino_reel/transform.c
    pebble/applib/ui/kino/kino_reel/unfold.c
    pebble/applib/ui/kino/kino_reel_custom.c
    pebble/applib/ui/scroll_layer.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/status_bar_layer.c
    pebble/applib/ui/window.c
    pebble/apps/system/timeline/peek_layer.c
    pebble/apps/system/timeline/text_node.c
    pebble/popups/notifications/notification_window.c
    pebble/popups/notifications/notifications_presented_list.c
    pebble/services/notifications/notification_image.c
    pebble/services/timeline/attribute.c
    pebble/services/timeline/layout_layer.c
    pebble/services/timeline/layout_node.c
    pebble/services/timeline/notification_layout.c
    pebble/services/timeline/swap_layer.c
    pebble/services/timeline/timeline_layout.c
    pebble/services/timeline/timeline_resources.c
    pebble/shell/system_theme.c
    pebble/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/stubs/stubs_clock.c
    kernel/timezone.c
    pebble/services/clock/time.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_NOTIFICATION_IMAGE_RECENTS=0
  TEST_IMAGES
)

pebble_clar_test(test_simple_dialog
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer text_layer
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    pebble/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/ui/dialogs/simple_dialog.c
    pebble/applib/ui/dialogs/dialog.c
    pebble/applib/ui/dialogs/dialog_private.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/kino/kino_layer.c
    pebble/applib/ui/kino/kino_player.c
    pebble/applib/ui/kino/kino_reel_custom.c
    pebble/applib/ui/kino/kino_reel/transform.c
    pebble/applib/ui/window.c
    pebble/applib/ui/menu_text_scroll.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/content_indicator.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_clar_test(test_emoji_fonts
  MODULES resources graphics_bitdepth gdraw png text
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/perimeter.c
    pebble/applib/graphics/text_render.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    pebble/applib/ui/menu_text_scroll.c
    pebble/shell/system_theme_style.c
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

pebble_clar_test(test_emoji_glyphs
  MODULES resources graphics_bitdepth gdraw png text
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/perimeter.c
    pebble/applib/graphics/text_render.c
    pebble/applib/graphics/text_resources.c
    pebble/tests/unit/support/fakes/fake_round_display.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES "FIRMWARE_EMOJI_DIR=\"${PBL_BASE}/pebble/resources/normal/base/pbf\""
  TEST_IMAGES
)

pebble_clar_test(test_expandable_dialog
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer text_layer
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    pebble/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/ui/action_bar_layer.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/content_indicator.c
    pebble/applib/ui/dialogs/dialog.c
    pebble/applib/ui/dialogs/dialog_private.c
    pebble/applib/ui/dialogs/expandable_dialog.c
    pebble/applib/ui/kino/kino_layer.c
    pebble/applib/ui/kino/kino_player.c
    pebble/applib/ui/kino/kino_reel/transform.c
    pebble/applib/ui/kino/kino_reel_custom.c
    pebble/applib/ui/menu_text_scroll.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/window.c
  PLATFORMS gabbro
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_clar_test(test_actionable_dialog
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    pebble/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/ui/action_bar_layer.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/dialogs/actionable_dialog.c
    pebble/applib/ui/dialogs/dialog.c
    pebble/applib/ui/dialogs/dialog_private.c
    pebble/applib/ui/kino/kino_layer.c
    pebble/applib/ui/kino/kino_player.c
    pebble/applib/ui/kino/kino_reel_custom.c
    pebble/applib/ui/window.c
  PLATFORMS gabbro
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_clar_test(test_text_layer
  MODULES gtypes
  SOURCES
    pebble/applib/ui/layer.c
    pebble/applib/ui/text_layer.c
)

pebble_clar_test(test_selection_windows
  MODULES resources graphics_bitdepth gdraw text_render png
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    pebble/applib/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/ui/date_time_selection_window_private.c
    pebble/applib/ui/selection_layer.c
    pebble/applib/ui/text_layer.c
    pebble/applib/ui/time_range_selection_window.c
    pebble/applib/ui/time_selection_window.c
    pebble/applib/ui/window.c
    pebble/shell/system_theme.c
    pebble/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/applib/pbl_std/strftime.c
    pebble/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/services/clock/time.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_clar_test(test_text_layer_flow
  MODULES gtypes text_layer
  SOURCES
    pebble/applib/ui/layer.c
)

pebble_clar_test(test_jumboji
  SOURCES
    pebble/applib/fonts/codepoint.c
    pebble/services/timeline/notification_layout.c
)

pebble_clar_test(test_timeline_peek
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    pebble/applib/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/kino/kino_layer.c
    pebble/applib/ui/kino/kino_player.c
    pebble/applib/ui/window.c
    pebble/apps/system/timeline/text_node.c
    pebble/popups/timeline/peek.c
    pebble/services/timeline/generic_layout.c
    pebble/services/timeline/layout_layer.c
    pebble/services/timeline/layout_node.c
    pebble/services/timeline/timeline_layout.c
    pebble/services/timeline/timeline_resources.c
    pebble/shell/system_theme.c
    pebble/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/stubs/stubs_clock.c
    pebble/tests/unit/support/stubs/stubs_timeline_layout.c
    pebble/tests/unit/support/stubs/stubs_timeline_peek.c
    pebble/applib/pbl_std/strftime.c
    pebble/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_clar_test(test_option_menu_window
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer
  SOURCES
    pebble/applib/graphics/gtransform.c
    pebble/applib/graphics/text_resources.c
    pebble/applib/ui/layer.c
    pebble/applib/ui/menu_layer_system_cells.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/applib/ui/animation_interpolate.c
    pebble/applib/ui/content_indicator.c
    pebble/applib/ui/menu_text_scroll.c
    pebble/applib/ui/option_menu_window.c
    pebble/applib/ui/shadows.c
    pebble/applib/ui/status_bar_layer.c
    pebble/applib/ui/window.c
    pebble/shell/system_theme.c
    pebble/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/applib/pbl_std/strftime.c
    pebble/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/services/clock/time.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

add_subdirectory(recognizer)
