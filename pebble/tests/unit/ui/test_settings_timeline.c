/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <apps/normal/system/settings/timeline.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/apps/system/settings/option_menu.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/kino/reel.h>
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

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

Window *settings_window_create(SettingsMenuItem category, const SettingsCallbacks *callbacks) {
  return nullptr;
}

void settings_menu_reload_data(SettingsMenuItem category) {
}

OptionMenu *settings_option_menu_push(const char *i18n_title_key,
                                      OptionMenuContentType content_type, int choice,
                                      const OptionMenuCallbacks *callbacks, uint16_t num_rows,
                                      bool icons_enabled, const char **rows, void *context) {
  return nullptr;
}

void timeline_peek_prefs_set_enabled(bool enabled) {
}

uint8_t timeline_prefs_get_settings_opened(void) {
  return 0;
}

void timeline_prefs_set_settings_opened(uint8_t version) {
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(settings_timeline) {
  system_theme_set_dark_mode(false);
  fake_graphics_context_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(settings_timeline) {
}

// Helpers
////////////////////////////////////

static void prv_render_first_use_dialog(void) {
  Window *window = settings_timeline_get_info()->init();
  window_set_on_screen(window, true, true);
  window_render(window, fake_graphics_context_get_context());
}

// Tests
////////////////////////////////////

PBL_TEST(settings_timeline, first_use) {
  prv_render_first_use_dialog();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(settings_timeline, first_use_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_render_first_use_dialog();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
