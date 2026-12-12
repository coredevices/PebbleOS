/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h"

#include <stdio.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/graphics_private.h>
#include <pebble/applib/graphics/graphics_private_raw.h>
#include <pebble/applib/ui/layer.h>
#include <pebble/applib/ui/window_private.h>

// Helper Functions
////////////////////////////////////
#include "8bit/test_framebuffer.h"
#include "test_graphics.h"

// Stubs
////////////////////////////////////
#include "graphics_common_stubs.h"

// State
////////////////////////////////////

typedef enum {
  GDrawRawFunctionTypeAssignHorizontalLine,
  GDrawRawFunctionTypeAssignVerticalLine,
  GDrawRawFunctionTypeBlendHorizontalLine,
  GDrawRawFunctionTypeBlendVerticalLine,
  GDrawRawFunctionTypeAssignHorizontalLineDelta,
  NumGDrawRawFunctionTypes
} GDrawRawFunctionType;

static unsigned int s_raw_drawing_function_counters[NumGDrawRawFunctionTypes];

// Setup and Teardown
////////////////////////////////////

static FrameBuffer *fb = nullptr;

// Setup
PBL_TEST_SETUP(graphics_draw_implementation) {
  fb = malloc(sizeof(FrameBuffer));
  framebuffer_init(fb, &(GSize){PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT});
  memset(s_raw_drawing_function_counters, 0, sizeof(s_raw_drawing_function_counters));
}

// Teardown
PBL_TEST_TEARDOWN(graphics_draw_implementation) {
  free(fb);
}

// Fake raw drawing functions
////////////////////////////////////

static void prv_fake_raw_assign_horizontal_line(GContext *ctx, int16_t y, Fixed_S16_3 x1,
                                                Fixed_S16_3 x2, GColor color) {
  s_raw_drawing_function_counters[GDrawRawFunctionTypeAssignHorizontalLine]++;
}

static void prv_fake_raw_assign_vertical_line(GContext *ctx, int16_t x, Fixed_S16_3 y1,
                                              Fixed_S16_3 y2, GColor color) {
  s_raw_drawing_function_counters[GDrawRawFunctionTypeAssignVerticalLine]++;
}

static void prv_fake_raw_blend_horizontal_line(GContext *ctx, int16_t y, int16_t x1, int16_t x2,
                                               GColor color) {
  s_raw_drawing_function_counters[GDrawRawFunctionTypeBlendHorizontalLine]++;
}

static void prv_fake_raw_blend_vertical_line(GContext *ctx, int16_t x, int16_t y1, int16_t y2,
                                             GColor color) {
  s_raw_drawing_function_counters[GDrawRawFunctionTypeBlendVerticalLine]++;
}

static void prv_fake_raw_assign_horizontal_line_delta(GContext *ctx, int16_t y, Fixed_S16_3 x1,
                                                      Fixed_S16_3 x2, int16_t left_aa_offset,
                                                      int16_t right_aa_offset,
                                                      int16_t clip_box_min_x,
                                                      int16_t clip_box_max_x, GColor color) {
  s_raw_drawing_function_counters[GDrawRawFunctionTypeAssignHorizontalLineDelta]++;
}

// Tests
////////////////////////////////////

#define CLIP_RECT_DRAW_BOX GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT)
#define CLIP_RECT_CLIP_BOX GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT)

PBL_TEST(graphics_draw_implementation, fill_circle_aa) {
  GContext ctx;
  test_graphics_context_init(&ctx, fb);
  setup_test_aa_sw(&ctx, fb, CLIP_RECT_CLIP_BOX, CLIP_RECT_DRAW_BOX, true, 1);

  // Set the draw implementation functions to the fake ones in this file that just increment some
  // counters, then call graphics_fill_circle() and check the values of the counters

  ctx.draw_state.draw_implementation = &(GDrawRawImplementation){
    .assign_horizontal_line = prv_fake_raw_assign_horizontal_line,
    .assign_vertical_line = prv_fake_raw_assign_vertical_line,
    .blend_horizontal_line = prv_fake_raw_blend_horizontal_line,
    .blend_vertical_line = prv_fake_raw_blend_vertical_line,
    .assign_horizontal_line_delta = prv_fake_raw_assign_horizontal_line_delta,
  };

  const GRect bounds = ctx.dest_bitmap.bounds;

  graphics_context_set_fill_color(&ctx, GColorBlack);
  graphics_fill_circle(&ctx, grect_center_point(&bounds), 5);

  pbl_test_assert_eq(11, s_raw_drawing_function_counters[GDrawRawFunctionTypeAssignHorizontalLine]);
  pbl_test_assert_eq(0, s_raw_drawing_function_counters[GDrawRawFunctionTypeAssignVerticalLine]);
  pbl_test_assert_eq(0, s_raw_drawing_function_counters[GDrawRawFunctionTypeBlendHorizontalLine]);
  pbl_test_assert_eq(0, s_raw_drawing_function_counters[GDrawRawFunctionTypeBlendVerticalLine]);
  pbl_test_assert_eq(
      0, s_raw_drawing_function_counters[GDrawRawFunctionTypeAssignHorizontalLineDelta]);
};
