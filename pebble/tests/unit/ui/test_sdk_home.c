/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl_test.h>
#include <pebble/applib/app.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/tick_timer_service.h>
#include <pebble/apps/sdk/app.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/services/clock.h>
#include <pebble/shell/sdk/shell_sdk.h>
#include <pebble/shell/sdk/watchface.h>
#include <pebble/shell/system_theme.h>

// Fakes
/////////////////////

#include <fake_graphics_context.h>
#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <support/fixtures/load_test_resources.h>

// Stubs
/////////////////////

#include <stubs_buffer.h>

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

AppInstallId shell_sdk_get_last_installed_app(void) {
  return INSTALL_ID_INVALID;
}

bool shell_sdk_last_installed_app_is_watchface(void) {
  return false;
}

static void *s_user_data;

void app_state_set_user_data(void *data) {
  s_user_data = data;
}

void *app_state_get_user_data(void) {
  return s_user_data;
}

void tick_timer_service_subscribe(TimeUnits tick_units, TickHandler handler) {
}

void tick_timer_service_unsubscribe(void) {
}

static Window *s_window;

void app_window_stack_push(Window *window, bool animated) {
  s_window = window;
  window_set_on_screen(window, true, true);
}

// The app is only on screen while its event loop runs
void app_event_loop(void) {
  window_render(s_window, fake_graphics_context_get_context());
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(sdk_home) {
  s_window = nullptr;
  system_theme_set_dark_mode(false);
  fake_graphics_context_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(sdk_home) {
}

// Tests
////////////////////////////////////

PBL_TEST(sdk_home, time) {
  sdk_app_get_info()->main_func();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(sdk_home, time_dark_mode) {
  system_theme_set_dark_mode(true);
  sdk_app_get_info()->main_func();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
