/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/normal/battery_ui.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/dialogs/dialog.h>
#include <pebble/ui/kino/layer.h>
#include <pebble/ui/kino/reel.h>
#include <pebble/ui/modals/modal_manager.h>
#include <resource/resource_ids.auto.h>

// Fakes
/////////////////////

#include <fake_content_indicator.h>
#include <fake_graphics_context.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <support/fixtures/load_test_resources.h>

// Stubs
/////////////////////

#include <stubs_buffer.h>

AnimationProgress animation_timing_scaled(AnimationProgress time_normalized,
                                          AnimationProgress interval_start,
                                          AnimationProgress interval_end) {
  return interval_end;
}

KinoReel *kino_reel_scale_segmented_create(KinoReel *from_reel, bool take_ownership,
                                           GRect screen_frame) {
  return nullptr;
}

void kino_reel_scale_segmented_set_deflate_effect(KinoReel *reel, int16_t expand) {
}

bool kino_reel_scale_segmented_set_delay_by_distance(KinoReel *reel, GPoint target) {
  return false;
}

void kino_reel_transform_set_from_frame(KinoReel *reel, GRect from) {
}

void kino_reel_transform_set_transform_duration(KinoReel *reel, uint32_t duration) {
}

static Window *s_window;

void window_stack_push(WindowStack *window_stack, Window *window, bool animated) {
  s_window = window;
  // Loaded right away, as battery_ui adjusts the loaded dialog after pushing it on round
  window_set_on_screen(window, true, true);
}

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

bool window_stack_remove(Window *window, bool animated) {
  return true;
}

WindowStack *modal_manager_get_window_stack(ModalPriority priority) {
  return nullptr;
}

const char *clock_get_relative_daypart_string(time_t timestamp, uint32_t hours_in_the_future) {
  return "tomorrow";
}

uint32_t battery_curve_get_hours_remaining(uint32_t percent_remaining) {
  return 24;
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(battery_popups) {
  s_window = nullptr;
  system_theme_set_dark_mode(false);
  fake_graphics_context_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(battery_popups) {
  battery_ui_dismiss_modal();
}

// Helpers
////////////////////////////////////

static void prv_render(void) {
  window_render(s_window, fake_graphics_context_get_context());
}

static void prv_render_charging(void) {
  battery_ui_display_plugged(50);
  // Partway up the rise of the level bar, which is drawn on top of the icon
  Dialog *dialog = (Dialog *)s_window;
  kino_reel_set_elapsed(kino_layer_get_reel(&dialog->icon_layer), 20000);
  window_render(s_window, fake_graphics_context_get_context());
}

// Tests
////////////////////////////////////

PBL_TEST(battery_popups, charging) {
  prv_render_charging();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(battery_popups, charging_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_render_charging();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(battery_popups, warning_low) {
  battery_ui_display_warning(20, BatteryUIWarningLevel_Low);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(battery_popups, warning_low_dark_mode) {
  system_theme_set_dark_mode(true);
  battery_ui_display_warning(20, BatteryUIWarningLevel_Low);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(battery_popups, warning_very_low) {
  battery_ui_display_warning(5, BatteryUIWarningLevel_VeryLow);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(battery_popups, warning_very_low_dark_mode) {
  system_theme_set_dark_mode(true);
  battery_ui_display_warning(5, BatteryUIWarningLevel_VeryLow);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(battery_popups, fully_charged) {
  battery_ui_display_fully_charged();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(battery_popups, fully_charged_dark_mode) {
  system_theme_set_dark_mode(true);
  battery_ui_display_fully_charged();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
