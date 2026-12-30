/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble_asserts.h>
#include <subsys/graphics/ui/layer.h>

// Stubs
////////////////////////////////////

GDrawState graphics_context_get_drawing_state(GContext *ctx) {
  return (GDrawState){};
}

bool graphics_release_frame_buffer(GContext *ctx, GBitmap *buffer) {
  return false;
}

void graphics_context_set_drawing_state(GContext *ctx, GDrawState draw_state) {
}

void window_schedule_render(struct Window *window) {
}

static bool s_process_manager_compiled_with_legacy2_sdk;

bool process_manager_compiled_with_legacy2_sdk(void) {
  return s_process_manager_compiled_with_legacy2_sdk;
}

// Setup
////////////////////////////////////

PBL_TEST_SETUP(layer_rect) {
  s_process_manager_compiled_with_legacy2_sdk = false;
}

PBL_TEST_TEARDOWN(layer_rect) {
}

// Tests
////////////////////////////////////

PBL_TEST(layer_rect, 2_x_extend_shrink) {
  Layer l;
  s_process_manager_compiled_with_legacy2_sdk = true;

  layer_init(&l, &GRect(10, 20, 30, 40));
  pbl_test_assert_grect_eq(l.bounds, GRect(0, 0, 30, 40));

  // expands
  layer_set_frame(&l, &GRect(10, 20, 300, 400));
  pbl_test_assert_grect_eq(l.bounds, GRect(0, 0, 300, 400));

  // only expands .h, keeps .w
  layer_set_frame(&l, &GRect(10, 20, 200, 500));
  pbl_test_assert_grect_eq(l.bounds, GRect(0, 0, 300, 500));
}

PBL_TEST(layer_rect, 3_x_sync_if_applicable) {
  Layer l;
  s_process_manager_compiled_with_legacy2_sdk = false;

  layer_init(&l, &GRect(10, 20, 30, 40));
  pbl_test_assert_grect_eq(l.bounds, GRect(0, 0, 30, 40));

  // expands
  layer_set_frame(&l, &GRect(10, 20, 300, 400));
  pbl_test_assert_grect_eq(l.bounds, GRect(0, 0, 300, 400));

  // keeps size in sync
  layer_set_frame(&l, &GRect(10, 20, 200, 500));
  pbl_test_assert_grect_eq(l.bounds, GRect(0, 0, 200, 500));

  // act as 2.x once bounds.origin is different from (0, 0)
  layer_set_bounds(&l, &GRect(1, 1, 200, 500));
  layer_set_frame(&l, &GRect(10, 20, 100, 600));
  pbl_test_assert_grect_eq(l.bounds, GRect(1, 1, 200, 599));

  // act as 2.x once bounds.size isn't same as frame.size
  layer_set_bounds(&l, &GRect(0, 0, 150, 600));
  layer_set_frame(&l, &GRect(10, 20, 100, 700));
  pbl_test_assert_grect_eq(l.bounds, GRect(0, 0, 150, 700));
}
