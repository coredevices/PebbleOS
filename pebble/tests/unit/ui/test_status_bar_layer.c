/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/list.h>
#include <pbl/util/utf8_string.h>

#include <pbl_test.h>
#include <pebble/applib/ui/status_bar_layer.h>
#include <pebble/graphics/ui/status_bar_layer.h>
#include <pebble/resource/resource.h>
#include <resource/resource_ids.auto.h>

// Fakes
////////////////////////////////////
#include <fake_fonts.h>

// Stubs
////////////////////////////////////
#include <pebble/shell/system_theme.h>

// Stubs
////////////////////////////////////
GContext *graphics_context_get_current_context(void) {
  return nullptr;
}

// Setup
////////////////////////////////////

ResourceCallbackHandle resource_watch(ResAppNum app_num, uint32_t resource_id,
                                      ResourceChangedCallback callback, void *data) {
  return (ResourceCallbackHandle){};
}

// Helpers
////////////////////////////////////

#define pbl_test_assert_status_bar_height(status_bar)                           \
  do {                                                                          \
    pbl_test_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_HEIGHT);  \
    pbl_test_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_HEIGHT); \
  } while (0);

// Tests
////////////////////////////////////

//! The height of the status bar should always be locked to STATUS_BAR_LAYER_HEIGHT.
//! Make sure that after marking dirty, it is always reset to STATUS_BAR_LAYER_HEIGHT.
PBL_TEST(status_bar_layer, modify_height) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);

  pbl_test_assert_status_bar_height(status_bar);

  GRect frame = status_bar.layer.frame;
  GRect bounds = status_bar.layer.bounds;

  frame.size.h = STATUS_BAR_LAYER_HEIGHT - 5;
  layer_set_frame(&status_bar.layer, &frame);
  pbl_test_assert_status_bar_height(status_bar);

  bounds.size.h = STATUS_BAR_LAYER_HEIGHT + 5;
  layer_set_bounds(&status_bar.layer, &bounds);
  pbl_test_assert_status_bar_height(status_bar);
}

//! Switching to the large-bold clock mode must grow the bar to the per-platform
//! large height, and that height must survive subsequent frame/bounds pokes
//! (the property-changed proc re-derives height from the mode).
PBL_TEST(status_bar_layer, large_bold_height) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);
  pbl_test_assert_status_bar_height(status_bar); // default height

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClockLargeBold);
  pbl_test_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);
  pbl_test_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);

  GRect frame = status_bar.layer.frame;
  frame.size.h = STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT - 5;
  layer_set_frame(&status_bar.layer, &frame);
  pbl_test_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);
  pbl_test_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);

  GRect bounds = status_bar.layer.bounds;
  bounds.size.h = STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT + 5;
  layer_set_bounds(&status_bar.layer, &bounds);
  pbl_test_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClock);
  pbl_test_assert_status_bar_height(status_bar); // back to default
}

//! Short titles are copied as is.
PBL_TEST(status_bar_layer, set_title_short) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);

  status_bar_layer_set_title(&status_bar, "Settings", false, false);
  pbl_test_assert_str_eq(status_bar_layer_get_title(&status_bar), "Settings");
}

//! Long multi-byte titles are cut on a codepoint boundary, ellipsized and NUL-terminated.
PBL_TEST(status_bar_layer, set_title_utf8_truncated) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);

  // 11 Cyrillic letters, 2 bytes each
  status_bar_layer_set_title(&status_bar, "ПІДСВІЧЕННЯ", false, false);

  const char *title = status_bar_layer_get_title(&status_bar);
  pbl_test_assert(strlen(title) < TITLE_TEXT_BUFFER_SIZE);
  pbl_test_assert_str_eq(title, "ПІДСВІЧЕ…");
  pbl_test_assert(pbl_utf8_is_valid_string(title));
}

//! The larger clock modes size the bar the same way, each to its own per-platform height.
PBL_TEST(status_bar_layer, extra_large_bold_and_huge_heights) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClockExtraLargeBold);
  pbl_test_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT);
  pbl_test_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT);

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClockHuge);
  pbl_test_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_HUGE_HEIGHT);
  pbl_test_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_HUGE_HEIGHT);

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClock);
  pbl_test_assert_status_bar_height(status_bar);
}
