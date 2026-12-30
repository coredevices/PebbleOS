/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/apps/core/spinner_ui_window.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/shell/system_theme.h>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(spinner_ui_window) {
  system_theme_set_dark_mode(false);
  fake_app_state_init();
}

PBL_TEST_TEARDOWN(spinner_ui_window) {
}

// Helpers
////////////////////////////////////

// The color recovery first use shows the spinner in
static void prv_render(void) {
  Window *window = spinner_ui_window_get(PBL_IF_COLOR_ELSE(GColorRed, GColorDarkGray));
  window_set_on_screen(window, true, true);
  window_render(window, fake_graphics_context_get_context());
}

// Tests
////////////////////////////////////

PBL_TEST(spinner_ui_window, spinner) {
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(spinner_ui_window, spinner_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_render();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
