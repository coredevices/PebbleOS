/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/ui/bitmap_layer.h>

// Stubs
/////////////////////

// Fakes
/////////////////////

static GRect s_graphics_draw_bitmap_in_rect__rect = GRectZero;

void graphics_draw_bitmap_in_rect(GContext *ctx, const GBitmap *src_bitmap, const GRect *rect) {
  s_graphics_draw_bitmap_in_rect__rect = *rect;
}

static bool s_legacy2_sdk;

bool process_manager_compiled_with_legacy2_sdk(void) {
  return s_legacy2_sdk;
}

// Test boilerplate
/////////////////////

PBL_TEST_SETUP(bitmap_layer) {
}

PBL_TEST_TEARDOWN(bitmap_layer) {
}

// Tests
//////////////////////

// Check that bitmaps get drawn in the right rect
// on recent SDKs but that a previous bug is kept for 2.x SDK
PBL_TEST(bitmap_layer, nonzero_bounds) {
  GContext ctx = {
    .draw_state = (GDrawState){
      .clip_box = GRect(0, 0, 144, 168),
      .drawing_box = GRect(0, 0, 144, 168),
    },
  };

  static const GRect BITMAP_LAYER_FRAME = GRect(0, 0, 640, 64);
  static const GRect BITMAP_LAYER_BOUNDS = GRect(-32, 0, 640, 64);
  static const GRect BITMAP_BOUNDS = GRect(0, 0, 640, 64);
  GBitmap bitmap = {
    .bounds = BITMAP_BOUNDS,
  };

  BitmapLayer layer;
  bitmap_layer_init(&layer, &BITMAP_LAYER_FRAME);
  bitmap_layer_set_bitmap(&layer, &bitmap);

  // set bounds with non-zero origin
  layer_set_bounds((Layer *)&layer, &BITMAP_LAYER_BOUNDS);

  // !legacy2
  s_legacy2_sdk = false;
  layer_render_tree((Layer *)&layer, &ctx);
  GRect expected_rect = BITMAP_BOUNDS;
  pbl_test_assert(grect_equal(&s_graphics_draw_bitmap_in_rect__rect, &expected_rect));
  // legacy2
  s_legacy2_sdk = true;
  layer_render_tree((Layer *)&layer, &ctx);
  expected_rect = BITMAP_LAYER_BOUNDS;
  pbl_test_assert(grect_equal(&s_graphics_draw_bitmap_in_rect__rect, &expected_rect));
}
