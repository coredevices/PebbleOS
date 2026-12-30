/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/math.h>
#include <pbl/util/testing.h>

#include <pebble/graphics/display.h>
#include <pebble/graphics/text/perimeter.h>

#if CONFIG_GRAPHICS_DISPLAY_ROUND
static uint16_t prv_triangle_side(uint16_t hypotenuse, uint16_t side) {
  // third side of triangle based on pythagorean theorem
  return integer_sqrt(PBL_ABS(((uint32_t)hypotenuse * hypotenuse) - ((uint32_t)side * side)));
}

PBL_T_STATIC GRangeHorizontal perimeter_for_circle(GRangeVertical vertical_range, GPoint center,
                                                   int32_t radius) {
  radius = PBL_MAX(0, radius);
  int32_t height = 0;
  int32_t width = 0;

  const int32_t top = center.y - radius;
  const int32_t bottom = center.y + radius;

  int32_t range_start = vertical_range.origin_y;
  int32_t range_end = vertical_range.origin_y + vertical_range.size_h;

  // Check if both top and bottom are outside but not surrounding the perimeter
  if ((range_start < top && range_end < top) || (range_start > bottom && range_end > bottom)) {
    return (GRangeHorizontal){0, 0};
  }

  range_start = PBL_CLAMP(range_start, top, bottom);
  range_end = PBL_CLAMP(range_end, top, bottom);

  // height of triangle from center to range start
  height = PBL_ABS(center.y - range_start);
  const int32_t start_width = prv_triangle_side(radius, height);

  // height of triangle from center to range end
  height = PBL_ABS(center.y - range_end);
  const int32_t end_width = prv_triangle_side(radius, height);

  width = PBL_MIN(start_width, end_width);

  return (GRangeHorizontal){.origin_x = center.x - width, .size_w = width * 2};
}

PBL_T_STATIC GRangeHorizontal perimeter_for_display_round(const GPerimeter *perimeter,
                                                          const GSize *ctx_size,
                                                          GRangeVertical vertical_range,
                                                          uint16_t inset) {
  const GRect frame = (GRect){GPointZero, *ctx_size};
  const GPoint center = grect_center_point(&frame);
  const int32_t radius = grect_shortest_side(frame) / 2 - inset;
  return perimeter_for_circle(vertical_range, center, radius);
}
#endif

#if !CONFIG_GRAPHICS_DISPLAY_ROUND
PBL_T_STATIC GRangeHorizontal perimeter_for_display_rect(const GPerimeter *perimeter,
                                                         const GSize *ctx_size,
                                                         GRangeVertical vertical_range,
                                                         uint16_t inset) {
  return (GRangeHorizontal){.origin_x = inset, .size_w = PBL_MAX(0, ctx_size->w - 2 * inset)};
}
#endif

const GPerimeter *const g_perimeter_for_display = &(const GPerimeter){
  .callback = GRAPHICS_IF_RECT_ELSE(perimeter_for_display_rect, perimeter_for_display_round),
};
