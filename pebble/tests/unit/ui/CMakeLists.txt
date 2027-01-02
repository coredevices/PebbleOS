# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pebble_unit_test(test_layer
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/draw/private_raw.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/subsys/graphics/ui/layer.c
    pebble/apps/common/applib/ui/layer_sdk.c
  DEFINES CONFIG_TOUCH
  PLATFORMS emery gabbro
)

pebble_unit_test(test_action_bar_layer
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/draw/gcolor_definitions.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
  PLATFORMS emery gabbro
  DEFINES CONFIG_ORIENTATION_MANAGER
)

pebble_unit_test(test_layer_rect
  SOURCES
    pebble/subsys/graphics/draw/private_raw.c
    pebble/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/subsys/graphics/ui/layer.c
)

pebble_unit_test(test_scroll_layer
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/scroll_layer.c
)

pebble_unit_test(test_scroll_layer_touch
  MODULES gtypes
  SOURCES
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/animation/timing.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/scroll_layer.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/subsys/graphics/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_status_bar_layer
  MODULES graphics text
  SOURCES
    pebble/apps/common/applib/graphics/8_bit/framebuffer.c
    pebble/subsys/graphics/draw/8_bit/bitblt_private.c
    pebble/subsys/graphics/text/render.c
    pebble/subsys/graphics/text/resources.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES FONT_KEY_GOTHIC_14="RESOURCE_ID_GOTHIC_14"
)

pebble_unit_test(test_animation
  MODULES gtypes
  SOURCES
    pebble/subsys/graphics/animation/animation.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/animation/timing.c
    pebble/subsys/graphics/animation/property_animation.c
    pebble/apps/common/applib/legacy2/ui/animation_original.c
    pebble/apps/common/applib/legacy2/ui/animation_legacy2.c
    pebble/apps/common/applib/legacy2/ui/property_animation_legacy2.c
    pebble/subsys/graphics/ui/layer.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fakes/fake_gbitmap_png.c
    pebble/apps/common/services/animation_service/service.c
  FUZZ
)

pebble_unit_test(test_animation_interpolate
  SOURCES
    pebble/subsys/graphics/animation/interpolate.c
)

pebble_unit_test(test_animation_timing
  SOURCES
    pebble/subsys/graphics/animation/timing.c
)

pebble_unit_test(test_kino_reel
  MODULES png gtypes
  SOURCES
    pebble/subsys/graphics/ui/layer.c
    pebble/apps/common/ui/kino/reel.c
    pebble/apps/common/ui/kino/reel_pdci.c
    pebble/apps/common/ui/kino/reel_pdcs.c
    pebble/apps/common/ui/kino/reel_gbitmap.c
    pebble/apps/common/ui/kino/reel_gbitmap_sequence.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/draw/gbitmap.c
    pebble/apps/common/applib/graphics/gbitmap_sdk.c
    pebble/subsys/graphics/animation/gbitmap_sequence.c
    pebble/subsys/graphics/draw/gdraw_command.c
    pebble/apps/common/applib/graphics/gdraw_command_sdk.c
    pebble/subsys/graphics/draw/gdraw_command_list.c
    pebble/subsys/graphics/draw/gdraw_command_image.c
    pebble/subsys/graphics/draw/gdraw_command_frame.c
    pebble/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/apps/common/applib/graphics/gdraw_command_sequence_sdk.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    pebble/tests/unit/support/fakes/fake_applib_resource.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  TEST_IMAGES
)

pebble_unit_test(test_kino_player
  MODULES png gtypes
  SOURCES
    pebble/subsys/graphics/draw/gbitmap.c
    pebble/apps/common/applib/graphics/gbitmap_sdk.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel.c
    pebble/apps/common/ui/kino/reel_pdci.c
    pebble/apps/common/ui/kino/reel_pdcs.c
    pebble/apps/common/ui/kino/reel_gbitmap.c
    pebble/apps/common/ui/kino/reel_gbitmap_sequence.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/animation/gbitmap_sequence.c
    pebble/subsys/graphics/draw/gdraw_command.c
    pebble/apps/common/applib/graphics/gdraw_command_sdk.c
    pebble/subsys/graphics/draw/gdraw_command_list.c
    pebble/subsys/graphics/draw/gdraw_command_image.c
    pebble/subsys/graphics/draw/gdraw_command_frame.c
    pebble/subsys/graphics/animation/gdraw_command_sequence.c
    pebble/apps/common/applib/graphics/gdraw_command_sequence_sdk.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/fakes/fake_resource_syscalls.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  TEST_IMAGES
)

pebble_unit_test(test_window_stack
  MODULES gtypes
  SOURCES
    pebble/apps/common/ui/app_window_stack.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/common/ui/window_manager.c
    pebble/subsys/graphics/ui/window_stack.c
    pebble/apps/common/ui/modals/modal_manager.c
    pebble/tests/unit/support/fakes/fake_animation.c
)

pebble_unit_test(test_modal_touch_nav
  MODULES gtypes
  SOURCES
    pebble/apps/common/ui/app_window_stack.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/common/ui/window_manager.c
    pebble/subsys/graphics/ui/window_stack.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/subsys/graphics/ui/recognizer/touch_nav.c
    pebble/apps/common/ui/modals/modal_manager.c
    pebble/tests/unit/support/fakes/fake_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_content_indicator
  SOURCES
    pebble/subsys/graphics/draw/gtypes.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/content_indicator.c
)

pebble_unit_test(test_menu_layer
  MODULES gtypes
  SOURCES
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/scroll_layer.c
    pebble/subsys/graphics/ui/menu_layer.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/animation/timing.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/subsys/graphics/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
)

pebble_unit_test(test_action_menu_layer
  MODULES gtypes
  SOURCES
    pebble/subsys/graphics/ui/action_menu_layer.c
    pebble/subsys/graphics/ui/action_menu_theme.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/scroll_layer.c
    pebble/subsys/graphics/ui/menu_layer.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/animation/timing.c
    pebble/subsys/graphics/ui/recognizer/recognizer.c
    pebble/subsys/graphics/ui/recognizer/manager.c
    pebble/subsys/graphics/ui/recognizer/pan.c
    pebble/subsys/graphics/ui/recognizer/swipe.c
    pebble/subsys/graphics/ui/recognizer/velocity.c
    pebble/subsys/graphics/ui/recognizer/tap.c
    pebble/subsys/graphics/ui/recognizer/touch_nav.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
  DEFINES CONFIG_TOUCH
  PLATFORMS emery gabbro
)

pebble_unit_test(test_menu_text_scroll
  SOURCES
    pebble/subsys/graphics/ui/menu_text_scroll.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
)

pebble_unit_test(test_menu_layer_system_cells
  MODULES resources graphics_bitdepth gdraw text_render png
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_fonts.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_action_menu_window
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/ui/action_menu_hierarchy.c
    pebble/subsys/graphics/ui/action_menu_layer.c
    pebble/subsys/graphics/ui/action_menu_theme.c
    pebble/subsys/graphics/ui/action_menu_window.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/ui/crumbs_layer.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/tests/unit/support/fakes/fake_firmware_emoji_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/apps/common/applib/ui/action_menu_window_sdk.c
  DEFINES "FIRMWARE_EMOJI_DIR=\"${PBL_BASE}/pebble/apps/normal/resources/base/pbf\""
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_notification_window
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/apps/common/ui/preferred_durations.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/apps/common/ui/action_button.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/animation/timing.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/scroll_layer.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/popups/notifications/notification_window.c
    pebble/apps/common/popups/notifications/notifications_presented_list.c
    pebble/apps/common/services/notifications/notification_image.c
    pebble/apps/common/services/timeline/attribute.c
    pebble/apps/common/services/timeline/layout_layer.c
    pebble/apps/common/services/timeline/layout_node.c
    pebble/apps/common/services/timeline/notification_layout.c
    pebble/apps/common/services/timeline/swap_layer.c
    pebble/apps/common/services/timeline/timeline_layout.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/stubs/stubs_clock.c
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_NOTIFICATION_IMAGE_RECENTS=0
  TEST_IMAGES
)

pebble_unit_test(test_simple_dialog
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer text_layer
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
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/apps/common/ui/dialogs/simple_dialog.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/content_indicator.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_emoji_fonts
  MODULES resources graphics_bitdepth gdraw png text
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/perimeter.c
    pebble/subsys/graphics/text/render.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/apps/common/shell/system_theme_style.c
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
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/perimeter.c
    pebble/subsys/graphics/text/render.c
    pebble/subsys/graphics/text/resources.c
    pebble/tests/unit/support/fakes/fake_round_display.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
  DEFINES "FIRMWARE_EMOJI_DIR=\"${PBL_BASE}/pebble/apps/normal/resources/base/pbf\""
  TEST_IMAGES
)

pebble_unit_test(test_expandable_dialog
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer text_layer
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
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/dialogs/expandable_dialog.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/window.c
  PLATFORMS gabbro
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_actionable_dialog
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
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
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/apps/common/ui/dialogs/actionable_dialog.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
  PLATFORMS gabbro
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_text_layer
  MODULES gtypes
  SOURCES
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/text_layer.c
)

pebble_unit_test(test_selection_windows
  MODULES resources graphics_bitdepth gdraw text_render png
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/apps/common/ui/date_time_selection_window_private.c
    pebble/apps/common/ui/selection_layer.c
    pebble/subsys/graphics/ui/text_layer.c
    pebble/apps/common/ui/time_range_selection_window.c
    pebble/apps/common/ui/time_selection_window.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
    pebble/apps/common/applib/ui/text_layer_sdk.c
  PLATFORMS emery gabbro flint
  TEST_IMAGES
)

pebble_unit_test(test_text_layer_flow
  MODULES gtypes text_layer
  SOURCES
    pebble/subsys/graphics/ui/layer.c
)

pebble_unit_test(test_jumboji
  SOURCES
    pebble/subsys/graphics/fonts/codepoint.c
    pebble/apps/common/services/timeline/notification_layout.c
)

pebble_unit_test(test_timeline_peek
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/text_node.c
    pebble/apps/common/popups/timeline/peek.c
    pebble/apps/common/services/timeline/generic_layout.c
    pebble/apps/common/services/timeline/layout_layer.c
    pebble/apps/common/services/timeline/layout_node.c
    pebble/apps/common/services/timeline/timeline_layout.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/tests/unit/support/stubs/stubs_clock.c
    pebble/tests/unit/support/stubs/stubs_timeline_layout.c
    pebble/tests/unit/support/stubs/stubs_timeline_peek.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_option_menu_window
  MODULES resources graphics_bitdepth gdraw text_render png menu_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/fixtures/screen_grid.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/apps/common/ui/option_menu_window.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fakes/fake_clock.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    kernel/timezone.c
    pebble/apps/common/services/clock/time.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

add_subdirectory(recognizer)

pebble_unit_test(test_battery_popups
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/apps/common/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/apps/normal/shell/normal/battery_ui.c
    pebble/apps/common/ui/dialogs/simple_dialog.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/content_indicator.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_low_power_face
  MODULES resources graphics_bitdepth gdraw text_render png time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/common/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/apps/normal/watch/low_power/face.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/animation/interpolate.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_mic_banner_ui
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_progress_ui
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/apps/common/apps/core/progress_ui.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/dialogs/simple_dialog.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/apps/common/ui/progress_layer.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_progress_window
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/apps/common/ui/progress_window.c
    pebble/apps/common/ui/progress_layer.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_sdk_home
  MODULES resources graphics_bitdepth gdraw text_render png time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/common/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/apps/normal/sdk/app.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1
  TEST_IMAGES
)

pebble_unit_test(test_send_text_no_contacts
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item menu_layer time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/apps/normal/system/send_text/send_text.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/subsys/graphics/ui/status_bar_layer.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_settings_factory_reset
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/apps/normal/system/settings/factory_reset.c
  OVERRIDES nimble_ble
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_settings_timeline
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/scroll_layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/apps/common/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/expandable_dialog.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/normal/system/settings/timeline.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/content_indicator.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_spinner_ui_window
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/apps/common/apps/core/spinner_ui_window.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_transcription_dialog
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/subsys/graphics/ui/content_indicator.c
    pebble/subsys/graphics/ui/scroll_layer.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/dialogs/expandable_dialog.c
    pebble/apps/common/applib/voice/transcription_dialog.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_voice_window
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/apps/common/applib/voice/loading_layer.c
    pebble/apps/common/ui/kino/reel/morph_square.c
    pebble/apps/common/ui/progress_layer.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_action_toggle
  MODULES resources graphics_bitdepth gdraw text_render png text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/menu_layer_system_cells.c
    pebble/apps/common/shell/system_theme_style.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/apps/common/ui/action_toggle.c
    pebble/apps/common/ui/dialogs/actionable_dialog.c
    pebble/apps/common/ui/dialogs/simple_dialog.c
    pebble/apps/common/ui/dialogs/dialog.c
    pebble/apps/common/ui/dialogs/private.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/subsys/graphics/ui/menu_text_scroll.c
    pebble/subsys/graphics/ui/shadows.c
    pebble/subsys/graphics/ui/content_indicator.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_phone_ui
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/inverter_layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel/morph_square.c
    pebble/apps/common/popups/phone_formatting.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/subsys/graphics/ui/status_bar_layer.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_bluetooth_pairing_window
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    pebble/subsys/graphics/ui/inverter_layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/subsys/graphics/ui/status_bar_layer.c
  PLATFORMS emery gabbro flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)

pebble_unit_test(test_compositor_slide_dark_transition
  MODULES resources graphics_bitdepth gdraw text_render png timeline_item time text_layer
  SOURCES
    pebble/subsys/graphics/draw/gtransform.c
    pebble/subsys/graphics/text/resources.c
    pebble/subsys/graphics/ui/layer.c
    subsys/logging/hexdump.c
    pebble/tests/unit/support/fakes/fake_animation.c
    pebble/tests/unit/support/fakes/fake_gbitmap_get_data_row.c
    pebble/tests/unit/support/fakes/fake_graphics_context.c
    pebble/tests/unit/support/fakes/fake_property_animation.c
    tests/unit/support/fakes/fake_rtc.c
    pebble/tests/unit/support/fakes/fake_tz_storage.c
    pebble/tests/unit/support/stubs/stubs_animation.c
    pebble/tests/unit/support/stubs/stubs_system_theme.c
    pebble/subsys/graphics/animation/gdraw_command_transforms.c
    pebble/subsys/graphics/draw/gpath_builder.c
    pebble/subsys/graphics/animation/interpolate.c
    pebble/subsys/graphics/ui/action_bar_layer.c
    pebble/apps/common/applib/ui/ui_metrics.c
    pebble/apps/common/ui/kino/layer.c
    pebble/apps/common/ui/kino/player.c
    pebble/apps/common/ui/kino/reel/scale_segmented.c
    pebble/apps/common/ui/kino/reel/transform.c
    pebble/apps/common/ui/kino/reel/unfold.c
    pebble/apps/common/ui/kino/reel_custom.c
    pebble/subsys/graphics/ui/window.c
    pebble/apps/normal/system/timeline/peek_layer.c
    pebble/apps/common/services/timeline/timeline_resources.c
    pebble/apps/common/shell/system_theme.c
    pebble/apps/common/shell/system_theme_style.c
    pebble/tests/unit/support/fixtures/resources/timeline_resource_table.auto.c
    pebble/apps/common/applib/pbl_std/strftime.c
    pebble/apps/common/applib/pbl_std/timelocal.c
    pebble/subsys/graphics/ui/status_bar_layer.c
    pebble/apps/common/services/compositor/compositor_transitions.c
    pebble/apps/common/services/compositor/default/compositor_slide_transitions.c
  PLATFORMS emery flint
  DEFINES USE_DISPLAY_PERIMETER_ON_FONT_LAYOUT=1 CONFIG_ORIENTATION_MANAGER
  TEST_IMAGES
)
