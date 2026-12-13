/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h"

#include <stdio.h>

#include <pbl/util/trig.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/window_private.h>

// Helper Functions
////////////////////////////////////
#include "test_graphics.h"
#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 1
#include "1bit/test_framebuffer.h"
#else
#include "8bit/test_framebuffer.h"
#endif

// Stubs
////////////////////////////////////
#include "graphics_common_stubs.h"

///////////////////////////////////////////////////////////
// Fakes
#include <fake_gbitmap_get_data_row.h>

// Setup
////////////////////////////////////
static GBitmap *test_image_bw;
static GBitmap *test_image_color;
static FrameBuffer *fb = nullptr;

#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 1
extern bool get_bitmap_bit(const GBitmap *bmp, int x, int y);
#elif CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
extern GColor get_bitmap_color(const GBitmap *bmp, int x, int y);
#endif

PBL_TEST_SETUP(graphics_draw_rotated_bitmap) {
  s_fake_data_row_handling = false;
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  test_image_bw = get_gbitmap_from_pbi("test_rotated_bitmap_no_litter.Xbit.pbi");
  pbl_test_assert(test_image_bw != nullptr);

  test_image_color = get_gbitmap_from_pbi("test_rotated_bitmap_redstar.Xbit.pbi");
  pbl_test_assert(test_image_color != nullptr);
}

PBL_TEST_TEARDOWN(graphics_draw_rotated_bitmap) {
  free(fb);
  if (test_image_bw) {
    if (test_image_bw->addr) {
      free(test_image_bw->addr);
    }
    free(test_image_bw);
  }

  if (test_image_color) {
    if (test_image_color->addr) {
      free(test_image_color->addr);
    }
    free(test_image_color);
  }
}

static void setup_test_rotate_bitmap(GContext *ctx, FrameBuffer *fb, GRect clip_box,
                                     GRect drawing_box, GCompOp compositing_mode) {
  test_graphics_context_reset(ctx, fb);

  GDrawState draw_state = {
    .clip_box = clip_box,
    .drawing_box = drawing_box,
    .compositing_mode = compositing_mode,
  };
  setup_test_context(
      ctx, (CTX_FLAG_DS_CLIP_BOX | CTX_FLAG_DS_DRAWING_BOX | CTX_FLAG_DS_COMPOSITING_MODE),
      &draw_state, nullptr);
}

#define ORIGIN_RECT_NO_CLIP GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT)

// Tests
////////////////////////////////////
PBL_TEST(graphics_draw_rotated_bitmap, get_color) {
#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 1
  pbl_test_check(get_bitmap_bit(test_image_bw, 8, 16) == 1);
  pbl_test_check(get_bitmap_bit(test_image_bw, 8, 24) == 0);
  pbl_test_check(get_bitmap_bit(test_image_color, 30, 2) == 0);
  pbl_test_check(get_bitmap_bit(test_image_color, 30, 10) == 0);
  pbl_test_check(get_bitmap_bit(test_image_color, 30, 30) == 1);
#elif CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
  pbl_test_check(gcolor_equal(get_bitmap_color(test_image_bw, 8, 16), GColorWhite));
  pbl_test_check(gcolor_equal(get_bitmap_color(test_image_bw, 8, 24), GColorBlack));
  pbl_test_check(gcolor_equal(get_bitmap_color(test_image_color, 30, 2), GColorClear));
  pbl_test_check(gcolor_equal(get_bitmap_color(test_image_color, 30, 10), GColorRed));
  pbl_test_check(gcolor_equal(get_bitmap_color(test_image_color, 30, 30), GColorScreaminGreen));
#endif
}

PBL_TEST(graphics_draw_rotated_bitmap, origin_bw_assign) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // No Clip, Angle 0
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPointZero, PBL_DEG_TO_TRIGANGLE(0),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_bw_assign_0.Xbit.pbi"));

  // Top-left corner rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPointZero, PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_bw_assign_corner_45.Xbit.pbi"));

  // Top-left center rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPoint(27, 40), PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_bw_assign_center_45.Xbit.pbi"));
}

PBL_TEST(graphics_draw_rotated_bitmap, origin_bw_set) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // No Clip, Angle 0
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpSet);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPointZero, PBL_DEG_TO_TRIGANGLE(0),
                               GPointZero);
  pbl_test_check(gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_bw_set_0.Xbit.pbi"));

  // Top-left corner rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpSet);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPointZero, PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_bw_set_corner_45.Xbit.pbi"));

  // Top-left center rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpSet);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPoint(27, 40), PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_bw_set_center_45.Xbit.pbi"));
}

PBL_TEST(graphics_draw_rotated_bitmap, offset_bw) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // No Clip, Angle 0, Offset
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPointZero, PBL_DEG_TO_TRIGANGLE(0),
                               GPoint(20, 20));
  pbl_test_check(gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_bw_0.Xbit.pbi"));

  // Top-left corner rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPointZero, PBL_DEG_TO_TRIGANGLE(45),
                               GPoint(20, 20));
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_bw_corner_45.Xbit.pbi"));

  // Top-left center rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_bw, GPoint(27, 40), PBL_DEG_TO_TRIGANGLE(45),
                               GPoint(20, 20));
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_bw_center_45.Xbit.pbi"));
}

PBL_TEST(graphics_draw_rotated_bitmap, origin_color_assign) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // No Clip, Angle 0
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPointZero, PBL_DEG_TO_TRIGANGLE(0),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_color_assign_0.Xbit.pbi"));

  // Top-left corner rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPointZero, PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(gbitmap_pbi_eq(&ctx.dest_bitmap,
                                "draw_rotated_bitmap_origin_color_assign_corner_45.Xbit.pbi"));

  // Top-left center rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(30, 30), PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(gbitmap_pbi_eq(&ctx.dest_bitmap,
                                "draw_rotated_bitmap_origin_color_assign_center_45.Xbit.pbi"));

  // Test transparency
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_context_set_fill_color(&ctx, GColorBlue);
  graphics_fill_rect(&ctx, &GRect(0, 0, 20, 10));
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(30, 30), PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(gbitmap_pbi_eq(
      &ctx.dest_bitmap, "draw_rotated_bitmap_origin_color_assign_center_45_transparent.Xbit.pbi"));
}

PBL_TEST(graphics_draw_rotated_bitmap, origin_color_set) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // No Clip, Angle 0
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpSet);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPointZero, PBL_DEG_TO_TRIGANGLE(0),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_color_set_0.Xbit.pbi"));

  // Top-left corner rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpSet);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPointZero, PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_color_set_corner_45.Xbit.pbi"));

  // Top-left center rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpSet);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(30, 30), PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_origin_color_set_center_45.Xbit.pbi"));

  // Test transparency
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpSet);
  graphics_context_set_fill_color(&ctx, GColorBlue);
  graphics_fill_rect(&ctx, &GRect(0, 0, 20, 10));
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(30, 30), PBL_DEG_TO_TRIGANGLE(45),
                               GPointZero);
  pbl_test_check(gbitmap_pbi_eq(
      &ctx.dest_bitmap, "draw_rotated_bitmap_origin_color_set_center_45_transparent.Xbit.pbi"));
}

PBL_TEST(graphics_draw_rotated_bitmap, offset_color) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // No Clip, Angle 0
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPointZero, PBL_DEG_TO_TRIGANGLE(0),
                               GPoint(20, 20));
  pbl_test_check(gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_color_0.Xbit.pbi"));

  // Top-left corner rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPointZero, PBL_DEG_TO_TRIGANGLE(45),
                               GPoint(20, 20));
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_color_corner_45.Xbit.pbi"));

  // Top-left center rotation point, Angle 45
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(30, 30), PBL_DEG_TO_TRIGANGLE(45),
                               GPoint(20, 20));
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_color_center_45.Xbit.pbi"));
}

PBL_TEST(graphics_draw_rotated_bitmap, offset_edge) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);

  // bottom edge center rotation point, Angle 2
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(30, 59), PBL_DEG_TO_TRIGANGLE(2),
                               GPoint(72, 84));
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_bottomedge_2.Xbit.pbi"));

  // top edge center rotation point, Angle 2
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(30, 1), PBL_DEG_TO_TRIGANGLE(2),
                               GPoint(72, 84));
  pbl_test_check(gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_topedge_2.Xbit.pbi"));

  // left edge center rotation point, Angle 2
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(1, 30), PBL_DEG_TO_TRIGANGLE(2),
                               GPoint(72, 84));
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_leftedge_2.Xbit.pbi"));

  // right edge center rotation point, Angle 2
  setup_test_rotate_bitmap(&ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(&ctx, test_image_color, GPoint(59, 30), PBL_DEG_TO_TRIGANGLE(2),
                               GPoint(72, 84));
  pbl_test_check(
      gbitmap_pbi_eq(&ctx.dest_bitmap, "draw_rotated_bitmap_offset_rightedge_2.Xbit.pbi"));
}

PBL_TEST(graphics_draw_rotated_bitmap, data_row_handling) {
  // Enable fake data row handling which will override the gbitmap_get_data_row_xxx() functions
  // with their fake counterparts in fake_gbitmap_get_data_row.c
  s_fake_data_row_handling = true;
  s_fake_data_row_handling_disable_vertical_flip = true;

  GContext *ctx = malloc(sizeof(GContext));
  test_graphics_context_init(ctx, fb);
  framebuffer_clear(fb);

  GBitmap *test_image = get_gbitmap_from_pbi("stamp.Xbit.pbi");
  pbl_test_assert(test_image != nullptr);

  // One pixel up/left of grect_center_point()
  GPoint center = GPoint(PBL_DISPLAY_WIDTH / 2 - 1, PBL_DISPLAY_HEIGHT / 2 - 1);

  // No Clip, Angle 0
  setup_test_rotate_bitmap(ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(
      ctx, test_image, GPoint(test_image->bounds.size.w / 2 - 1, test_image->bounds.size.h / 2 - 1),
      PBL_DEG_TO_TRIGANGLE(0), center);
  pbl_test_check(gbitmap_pbi_eq(&ctx->dest_bitmap, "draw_rotated_bitmap_stamp_0deg.Xbit.pbi"));

  // Top-left corner rotation point, Angle 45
  setup_test_rotate_bitmap(ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(ctx, test_image, GPoint(71, 71), PBL_DEG_TO_TRIGANGLE(45), center);
  pbl_test_check(gbitmap_pbi_eq(&ctx->dest_bitmap, "draw_rotated_bitmap_stamp_45deg.Xbit.pbi"));
  // Top-left corner rotation point, Angle 180
  setup_test_rotate_bitmap(ctx, fb, ORIGIN_RECT_NO_CLIP, ORIGIN_RECT_NO_CLIP, GCompOpAssign);
  graphics_draw_rotated_bitmap(ctx, test_image, GPoint(71, 71), PBL_DEG_TO_TRIGANGLE(180), center);
  pbl_test_check(gbitmap_pbi_eq(&ctx->dest_bitmap, "draw_rotated_bitmap_stamp_180deg.Xbit.pbi"));
}
