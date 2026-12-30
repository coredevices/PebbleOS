/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/draw/gtypes.h>
#include <pebble_asserts.h>

PBL_TEST(gtypes, blend_all_colors) {
  for (int src = 0; src < 64; ++src) {
    for (int dest = 0; dest < 64; ++dest) {
      const GColor8 a = {.argb = src | 0x40};
      const GColor8 b = {.argb = dest | 0x80};
      pbl_test_assert_eq(gcolor_blend(a, b, 0).argb, b.argb);
      pbl_test_assert_eq(gcolor_blend(a, b, 3).argb, a.argb);
      for (int weight = 1; weight <= 2; ++weight) {
        int expected = 0xc0;
        for (int shift = 0; shift <= 4; shift += 2) {
          int s = (src >> shift) & 3;
          int d = (dest >> shift) & 3;
          expected |= ((s * weight + d * (3 - weight) + 1) / 3) << shift;
        }
        pbl_test_assert_eq(gcolor_blend(a, b, weight).argb, expected);
      }
    }
  }
}

// stubs

/////////////////////////////

PBL_TEST(gtypes, gpoint_scale_by_gsize) {
  GSize from = GSize(10, 20);
  GSize to = GSize(20, 40);
  GPoint point = GPoint(10, 10);
  GPoint result = GPointZero;

  result = gpoint_scale_by_gsize(point, from, to);
  pbl_test_assert_eq(result.x, 20);
  pbl_test_assert_eq(result.y, 20);
}

PBL_TEST(gtypes, gpoint_scale_by_gsize_from_zero) {
  GSize from = GSizeZero;
  GSize to = GSize(20, 40);
  GPoint point = GPoint(10, 10);
  GPoint result = GPointZero;

  result = gpoint_scale_by_gsize(point, from, to);
  pbl_test_assert_eq(result.x, 0);
  pbl_test_assert_eq(result.y, 0);
}

PBL_TEST(gtypes, gpoint_scale_by_gsize_to_zero) {
  GSize from = GSize(10, 20);
  GSize to = GSizeZero;
  GPoint point = GPoint(10, 10);
  GPoint result = GPointZero;

  result = gpoint_scale_by_gsize(point, from, to);
  pbl_test_assert_eq(result.x, 0);
  pbl_test_assert_eq(result.y, 0);
}

#define pbl_test_assert_insets_eq(i1, i2)     \
  do {                                        \
    pbl_test_assert_eq(i1.top, i2.top);       \
    pbl_test_assert_eq(i1.right, i2.right);   \
    pbl_test_assert_eq(i1.bottom, i2.bottom); \
    pbl_test_assert_eq(i1.left, i2.left);     \
  } while (0)

PBL_TEST(gtypes, gedge_insets) {
  GEdgeInsets g4 = (GEdgeInsets){.top = 1, .right = 2, .bottom = 3, .left = 4};
  pbl_test_assert_insets_eq(GEdgeInsets(1, 2, 3, 4), g4);

  GEdgeInsets g3 = (GEdgeInsets){.top = 1, .right = 2, .bottom = 3, .left = 2};
  pbl_test_assert_insets_eq(GEdgeInsets(1, 2, 3), g3);

  GEdgeInsets g2 = (GEdgeInsets){.top = 1, .right = 2, .bottom = 1, .left = 2};
  pbl_test_assert_insets_eq(GEdgeInsets(1, 2), g2);

  GEdgeInsets g1 = (GEdgeInsets){.top = 1, .right = 1, .bottom = 1, .left = 1};
  pbl_test_assert_insets_eq(GEdgeInsets(1), g1);
}

PBL_TEST(gtypes, grect_longest_side) {
  pbl_test_assert_eq(0, grect_longest_side(GRectZero));
  pbl_test_assert_eq(20, grect_longest_side(GRect(0, 0, 10, 20)));
  pbl_test_assert_eq(20, grect_longest_side(GRect(0, 0, 20, 10)));
  pbl_test_assert_eq(20, grect_longest_side(GRect(0, 0, 10, -20)));
  pbl_test_assert_eq(20, grect_longest_side(GRect(0, 0, -20, 10)));
}

PBL_TEST(gtypes, grect_shortest_side) {
  pbl_test_assert_eq(0, grect_shortest_side(GRectZero));
  pbl_test_assert_eq(10, grect_shortest_side(GRect(0, 0, 10, 20)));
  pbl_test_assert_eq(10, grect_shortest_side(GRect(0, 0, 20, 10)));
  pbl_test_assert_eq(10, grect_shortest_side(GRect(0, 0, 10, -20)));
  pbl_test_assert_eq(10, grect_shortest_side(GRect(0, 0, -20, 10)));
}

PBL_TEST(gtypes, grect_union) {
  GRect r1 = GRect(10, 20, 30, 40);
  GRect r2 = GRect(5, 50, 10, 20);
  pbl_test_assert_grect_eq(GRect(5, 20, 35, 50), grect_union(&r1, &r2));

  r1 = GRect(0, 0, 260, 260);
  r2 = GRect(0, 0, 260, 16);
  pbl_test_assert_grect_eq(GRect(0, 0, 260, 260), grect_union(&r1, &r2));

  r1 = GRect(-10, -20, 30, 40);
  r2 = GRect(100, 300, 10, 10);
  pbl_test_assert_grect_eq(GRect(-10, -20, 120, 330), grect_union(&r1, &r2));
}

PBL_TEST(gtypes, grect_inset) {
  GRect rect = GRect(10, 20, 30, 40);
  pbl_test_assert_grect_eq(GRect(12, 23, 26, 34), grect_inset_internal(rect, 2, 3));
  pbl_test_assert_grect_eq(GRect(7, 18, 36, 44), grect_inset_internal(rect, -3, -2));
}

PBL_TEST(gtypes, grect_inset_standardizes) {
  GRect rect = GRect(100, 100, -30, -40);
  pbl_test_assert_grect_eq(GRect(70, 60, 30, 40), grect_inset_internal(rect, 0, 0));
  pbl_test_assert_grect_eq(GRect(72, 63, 26, 34), grect_inset_internal(rect, 2, 3));
}

PBL_TEST(gtypes, grect_inset_returns_zero_rect_for_large_insets) {
  GRect rect = GRect(10, 20, 30, 40);
  pbl_test_assert_grect_eq(GRect(25, 20, 0, 40), grect_inset_internal(rect, 15, 0));
  pbl_test_assert_grect_eq(GRectZero, grect_inset_internal(rect, 16, 0));

  pbl_test_assert_grect_eq(GRect(10, 40, 30, 0), grect_inset_internal(rect, 0, 20));
  pbl_test_assert_grect_eq(GRectZero, grect_inset_internal(rect, 0, 21));

  pbl_test_assert_grect_eq(GRectZero, grect_inset_internal(rect, 16, 21));
}

PBL_TEST(gtypes, grect_crop_asserts_for_large_insets) {
  GRect rect = GRect(10, 20, 30, 40);
  pbl_test_assert_grect_eq(GRect(25, 35, 0, 10), grect_crop(rect, 15));
  pbl_test_assert_panic(grect_crop(rect, 16));
}

PBL_TEST(gtypes, pbl_if_rect_else) {
#if defined(CONFIG_PLATFORM_FLINT) || defined(CONFIG_PLATFORM_EMERY)
  pbl_test_assert_eq(1, PBL_IF_RECT_ELSE(1, 2));
#elifdef CONFIG_PLATFORM_GABBRO
  pbl_test_assert_eq(2, PBL_IF_RECT_ELSE(1, 2));
#else
#error "unknown platform"
#endif
}

PBL_TEST(gtypes, pbl_if_round_else) {
#if defined(CONFIG_PLATFORM_FLINT) || defined(CONFIG_PLATFORM_EMERY)
  pbl_test_assert_eq(2, PBL_IF_ROUND_ELSE(1, 2));
#elifdef CONFIG_PLATFORM_GABBRO
  pbl_test_assert_eq(1, PBL_IF_ROUND_ELSE(1, 2));
#else
#error "unknown platform"
#endif
}

PBL_TEST(gtypes, pbl_if_bw_else) {
#if defined(CONFIG_PLATFORM_FLINT)
  pbl_test_assert_eq(1, PBL_IF_BW_ELSE(1, 2));
#elif defined(CONFIG_PLATFORM_EMERY) || defined(CONFIG_PLATFORM_GABBRO)
  pbl_test_assert_eq(2, PBL_IF_BW_ELSE(1, 2));
#else
#error "unknown platform"
#endif
}

PBL_TEST(gtypes, pbl_if_color_else) {
#if defined(CONFIG_PLATFORM_FLINT)
  pbl_test_assert_eq(2, PBL_IF_COLOR_ELSE(1, 2));
#elif defined(CONFIG_PLATFORM_EMERY) || defined(CONFIG_PLATFORM_GABBRO)
  pbl_test_assert_eq(1, PBL_IF_COLOR_ELSE(1, 2));
#else
#error "unknown platform"
#endif
}

PBL_TEST(gtypes, color_fallback) {
#if defined(CONFIG_PLATFORM_FLINT)
  pbl_test_assert_eq(2, COLOR_FALLBACK(1, 2));
#elif defined(CONFIG_PLATFORM_EMERY) || defined(CONFIG_PLATFORM_GABBRO)
  pbl_test_assert_eq(1, COLOR_FALLBACK(1, 2));
#else
#error "unknown platform"
#endif
}
