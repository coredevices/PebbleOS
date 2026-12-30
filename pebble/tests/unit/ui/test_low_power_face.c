/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl_test.h>
#include <pebble/applib/app.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/tick_timer_service.h>
#include <pebble/apps/watch/low_power/face.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/services/clock.h>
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

void clock_get_time_tm(struct pbl_tm *time_tm) {
  *time_tm = (struct pbl_tm){.tm_hour = 10, .tm_min = 9, .tm_mday = 28, .tm_mon = 11};
}

size_t clock_get_date_tm(char *buffer, int buf_size, const struct pbl_tm *time_tm) {
  return snprintf(buffer, buf_size, "Mon, Dec 28");
}

bool clock_is_24h_style(void) {
  return true;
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

PBL_TEST_SETUP(low_power_face) {
  s_window = nullptr;
  system_theme_set_dark_mode(false);
  fake_graphics_context_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(low_power_face) {
}

// Tests
////////////////////////////////////

PBL_TEST(low_power_face, time) {
  ((const PebbleProcessMdSystem *)low_power_face_get_app_info())->common.main_func();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(low_power_face, time_dark_mode) {
  system_theme_set_dark_mode(true);
  ((const PebbleProcessMdSystem *)low_power_face_get_app_info())->common.main_func();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
