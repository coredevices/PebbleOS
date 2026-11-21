/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/list.h>

#include <applib/graphics/utf8.h>
#include <applib/ui/status_bar_layer.h>
#include <clar.h>
#include <resource/resource.h>
#include <resource/resource_ids.auto.h>

// Fakes
////////////////////////////////////
#include <fake_fonts.h>

// Stubs
////////////////////////////////////
#include <shell/system_theme.h>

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

#define cl_assert_status_bar_height(status_bar)                           \
  do {                                                                    \
    cl_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_HEIGHT);  \
    cl_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_HEIGHT); \
  } while (0);

// Tests
////////////////////////////////////

//! The height of the status bar should always be locked to STATUS_BAR_LAYER_HEIGHT.
//! Make sure that after marking dirty, it is always reset to STATUS_BAR_LAYER_HEIGHT.
void test_status_bar_layer__modify_height(void) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);

  cl_assert_status_bar_height(status_bar);

  GRect frame = status_bar.layer.frame;
  GRect bounds = status_bar.layer.bounds;

  frame.size.h = STATUS_BAR_LAYER_HEIGHT - 5;
  layer_set_frame(&status_bar.layer, &frame);
  cl_assert_status_bar_height(status_bar);

  bounds.size.h = STATUS_BAR_LAYER_HEIGHT + 5;
  layer_set_bounds(&status_bar.layer, &bounds);
  cl_assert_status_bar_height(status_bar);
}

//! Switching to the large-bold clock mode must grow the bar to the per-platform
//! large height, and that height must survive subsequent frame/bounds pokes
//! (the property-changed proc re-derives height from the mode).
void test_status_bar_layer__large_bold_height(void) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);
  cl_assert_status_bar_height(status_bar); // default height

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClockLargeBold);
  cl_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);
  cl_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);

  GRect frame = status_bar.layer.frame;
  frame.size.h = STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT - 5;
  layer_set_frame(&status_bar.layer, &frame);
  cl_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);
  cl_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);

  GRect bounds = status_bar.layer.bounds;
  bounds.size.h = STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT + 5;
  layer_set_bounds(&status_bar.layer, &bounds);
  cl_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT);

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClock);
  cl_assert_status_bar_height(status_bar); // back to default
}

//! Short titles are copied as is.
void test_status_bar_layer__set_title_short(void) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);

  status_bar_layer_set_title(&status_bar, "Settings", false, false);
  cl_assert_equal_s(status_bar_layer_get_title(&status_bar), "Settings");
}

//! Long multi-byte titles are cut on a codepoint boundary, ellipsized and NUL-terminated.
void test_status_bar_layer__set_title_utf8_truncated(void) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);

  // 11 Cyrillic letters, 2 bytes each
  status_bar_layer_set_title(&status_bar, "ПІДСВІЧЕННЯ", false, false);

  const char *title = status_bar_layer_get_title(&status_bar);
  cl_assert(strlen(title) < TITLE_TEXT_BUFFER_SIZE);
  cl_assert_equal_s(title, "ПІДСВІЧЕ…");
  cl_assert(utf8_is_valid_string(title));
}

//! The larger clock modes size the bar the same way, each to its own per-platform height.
void test_status_bar_layer__extra_large_bold_and_huge_heights(void) {
  StatusBarLayer status_bar;
  status_bar_layer_init(&status_bar);

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClockExtraLargeBold);
  cl_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT);
  cl_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT);

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClockHuge);
  cl_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_HUGE_HEIGHT);
  cl_assert(status_bar.layer.bounds.size.h == STATUS_BAR_LAYER_HUGE_HEIGHT);

  // The Outlined variants size the bar like their plain counterparts.
  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClockExtraLargeBoldOutlined);
  cl_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT);
  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClockHugeOutlined);
  cl_assert(status_bar.layer.frame.size.h == STATUS_BAR_LAYER_HUGE_HEIGHT);

  status_bar_layer_set_mode(&status_bar, StatusBarLayerModeClock);
  cl_assert_status_bar_height(status_bar);
}
