/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/progress_window.h>
#include <resource/resource_ids.auto.h>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static ProgressWindow s_progress_window;

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(progress_window) {
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(progress_window) {
}

// Helpers
////////////////////////////////////

static void prv_push(void) {
  progress_window_init(&s_progress_window);
  window_set_on_screen(&s_progress_window.window, true, true);
}

static void prv_render(void) {
  window_render(&s_progress_window.window, fake_graphics_context_get_context());
}

static void prv_render_bar(void) {
  prv_push();
  progress_window_set_progress(&s_progress_window, 60);
  prv_render();
}

static void prv_render_failure(void) {
  prv_push();
  progress_window_set_result_failure(&s_progress_window, TIMELINE_RESOURCE_GENERIC_WARNING,
                                     "Update failed", 0 /* delay */);
  // The bar shrinks away and the peek layer unfolds its icon
  fake_animation_complete(s_progress_window.result_animation);
  fake_animation_complete(s_progress_window.peek_layer.kino_layer.player.animation);
  prv_render();
}

// Tests
////////////////////////////////////

PBL_TEST(progress_window, bar) {
  prv_render_bar();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(progress_window, bar_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_render_bar();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(progress_window, failure) {
  prv_render_failure();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(progress_window, failure_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_render_failure();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
