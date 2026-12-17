/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <pbl/util/trig.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/graphics/text/perimeter.h>
#ifndef M_PI
// M_PI doesn't exist in Linux
#define M_PI 3.14159265358979323846 /* pi */
#endif
#define DEG2RAD(a) (M_PI / 180 * (a))

// Stubs
////////////////////////////////////

#define BETWEEN(val, low, high) (val >= low && val <= high) ? true : false

// Tests
////////////////////////////////////

GRangeHorizontal perimeter_for_circle(GRangeVertical vertical_range, GPoint center, int32_t radius);
GRangeHorizontal perimeter_for_display_round(const GPerimeter *perimeter, const GSize *ctx_size,
                                             GRangeVertical vertical_range, uint16_t inset);
GRangeHorizontal perimeter_for_display_rect(const GPerimeter *perimeter, const GSize *ctx_size,
                                            GRangeVertical vertical_range, uint16_t inset);

// perimeter_for_circle and perimeter_for_display_round exist only on round
// displays, perimeter_for_display_rect only on rectangular ones.
#if PBL_ROUND
PBL_TEST(perimeter, perimeter_for_circle) {
  GRect bounds = GRect(0, 0, 180, 180);
  GPoint center = grect_center_point(&bounds);
  int16_t radius = bounds.size.w / 2;

  // test robustness of perimeter_horizontal_range_for_circle
  for (int y = 0; y < bounds.size.h; y++) {
    GRangeHorizontal h_range =
        perimeter_for_circle((GRangeVertical){.origin_y = y, .size_h = 0}, center, radius);

    // internally we use integer_sqrt, which causes precision loss
    // so we need to mirror some of the fixed point truncation here
    int16_t height = 90 - y;
    int16_t width = sqrt(radius * radius - height * height);
    int16_t test_origin = 90 - width;

    // Due to integer math and truncation, we need to test +-1
    pbl_test_assert(BETWEEN(h_range.origin_x, test_origin - 1, test_origin + 1));
    pbl_test_assert(BETWEEN(h_range.size_w, (width - 1) * 2, (width + 1) * 2));
  }
}
#endif

#define pbl_test_assert_rangehorizontal_eq(r1, r2)    \
  do {                                                \
    pbl_test_assert_eq((r1).origin_x, (r2).origin_x); \
    pbl_test_assert_eq((r1).size_w, (r2).size_w);     \
  } while (0)

#if PBL_RECT
PBL_TEST(perimeter, perimeter_for_display_rect) {
  GPerimeter p = {
    .callback = perimeter_for_display_rect,
  };
  const GSize ctx_size = GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  GRangeVertical r = {.origin_y = 10, .size_h = 10};

  GRangeHorizontal expected = (GRangeHorizontal){.origin_x = 0, .size_w = PBL_DISPLAY_WIDTH};
  pbl_test_assert_rangehorizontal_eq(expected, perimeter_for_display_rect(&p, &ctx_size, r, 0));
  expected = (GRangeHorizontal){.origin_x = 5, .size_w = PBL_DISPLAY_WIDTH - 10};
  pbl_test_assert_rangehorizontal_eq(expected, perimeter_for_display_rect(&p, &ctx_size, r, 5));
  pbl_test_assert_eq(0, perimeter_for_display_rect(&p, &ctx_size, r, 500).size_w);
}
#endif

#if PBL_ROUND
PBL_TEST(perimeter, perimeter_for_display_round) {
  GPerimeter p = {
    .callback = perimeter_for_display_round,
  };
  GRangeVertical r = {.origin_y = 10, .size_h = 10};
  const GSize ctx_size = GSize(PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);
  const GRect disp = GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT);

  GRangeHorizontal expected =
      perimeter_for_circle(r, grect_center_point(&disp), grect_shortest_side(disp) / 2);
  pbl_test_assert_rangehorizontal_eq(expected, perimeter_for_display_round(&p, &ctx_size, r, 0));
  expected = perimeter_for_circle(r, grect_center_point(&disp), grect_shortest_side(disp) / 2 - 5);
  pbl_test_assert_rangehorizontal_eq(expected, perimeter_for_display_round(&p, &ctx_size, r, 5));
  pbl_test_assert_eq(0, perimeter_for_display_round(&p, &ctx_size, r, 500).size_w);
}
#endif

PBL_TEST(perimeter, g_perimeter_for_display) {
  GPerimeterCallback expected =
      PBL_IF_RECT_ELSE(perimeter_for_display_rect, perimeter_for_display_round);
  pbl_test_assert_ptr_eq(expected, g_perimeter_for_display->callback);
}
