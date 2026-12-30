/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

// Included for its static request and completion handlers
#include <apps/common/popups/bluetooth_pairing_ui.c>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static Window *s_window;

void modal_window_push(Window *window, ModalPriority priority, bool animated) {
  s_window = window;
  window_set_on_screen(window, true, true);
}

void pbl_bt_pairing_confirm(uint16_t conn_handle, bool is_confirmed) {
}

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(bluetooth_pairing_window) {
  s_window = nullptr;
  s_data_ptr = nullptr;
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(bluetooth_pairing_window) {
}

// Helpers
////////////////////////////////////

static void prv_request(void) {
  struct prv_request request = {
    .device_name = "Pebble 1234",
    .confirmation_token = "123456",
  };
  prv_handle_confirmation_request(&request);
}

static void prv_render(void) {
  // The last frame of the icon's animation
  KinoReel *reel = kino_layer_get_reel(&s_data_ptr->kino_layer);
  kino_reel_set_elapsed(reel, kino_reel_get_duration(reel));
  window_render(s_window, fake_graphics_context_get_context());
}

// Tests
////////////////////////////////////

PBL_TEST(bluetooth_pairing_window, confirm) {
  prv_request();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(bluetooth_pairing_window, confirm_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_request();
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(bluetooth_pairing_window, success) {
  prv_request();
  prv_handle_pairing_complete(true /* success */);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(bluetooth_pairing_window, success_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_request();
  prv_handle_pairing_complete(true /* success */);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
