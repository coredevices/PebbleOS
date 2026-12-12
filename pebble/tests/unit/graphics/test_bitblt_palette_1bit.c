/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h"

#include <stdio.h>
#include <string.h>

#include <applib/graphics/bitblt_private.h>
#include <pbl_test.h>
#include <pebble/applib/graphics/1_bit/framebuffer.h>
#include <pebble/applib/graphics/bitblt.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/graphics_private.h>
#include <pebble/applib/graphics/gtypes.h>

// Stubs
////////////////////////////////////
#include "graphics_common_stubs.h"
#include "test_graphics.h"

extern void prv_apply_tint_color(GColor *color, GColor tint_color);

static uint8_t s_dest_data[100 * 100];
static GBitmap s_dest_bitmap = {
  .addr = s_dest_data,
  .row_size_bytes = 16,
  .info.format = GBitmapFormat1Bit,
  .info.version = GBITMAP_VERSION_CURRENT,
  .bounds = GRect(0, 0, 100, 100)
};
// Tests
////////////////////////////////////

// setup and teardown
PBL_TEST_SETUP(bitblt_palette_1bit) {
  // Set dest bitmap to white
  memset(s_dest_data, 0b11111111, sizeof(s_dest_data));
}

PBL_TEST_TEARDOWN(bitblt_palette_1bit) {
}

// Test images reside in "pebble/tests/unit/support/test_images/".
// The wscript will convert them from PNGs in that directory to PBIs in the build directory.

// Tests assign, from same size to same size.
// Setup:
//   - Source is 50x50, the left half is semi transparent orange and the right half is orange.
//   - Dest is 100x100, white.
// Result:
//   - All dithered gray.
PBL_TEST(bitblt_palette_1bit, 1bit_palette_to_1bit_assign) {
  GBitmap *src_bitmap = get_gbitmap_from_pbi("test_bitblt_palette_1bit__1bit_palette_to_1bit.pbi");

  bitblt_bitmap_into_bitmap(&s_dest_bitmap, src_bitmap, GPointZero, GCompOpAssign, GColorWhite);
  pbl_test_assert(gbitmap_pbi_eq(
      &s_dest_bitmap, "test_bitblt_palette_1bit__1bit_palette_to_1bit_assign-expect.pbi"));

  gbitmap_destroy(src_bitmap);
}

// Test images reside in "pebble/tests/unit/support/test_images/".
// The wscript will convert them from PNGs in that directory to PBIs in the build directory.

// Tests assign, from same size to same size.
// Setup:
//   - Source is 50x50, the left half is semi transparent orange and the right half is orange.
//   - Dest is 100x100, white.
// Result:
//   - The left half will be white and the right half will be dithered gray.
PBL_TEST(bitblt_palette_1bit, 1bit_palette_to_1bit_set) {
  GBitmap *src_bitmap = get_gbitmap_from_pbi("test_bitblt_palette_1bit__1bit_palette_to_1bit.pbi");

  bitblt_bitmap_into_bitmap(&s_dest_bitmap, src_bitmap, GPointZero, GCompOpSet, GColorWhite);
  pbl_test_assert(gbitmap_pbi_eq(&s_dest_bitmap,
                                 "test_bitblt_palette_1bit__1bit_palette_to_1bit_set-expect.pbi"));

  gbitmap_destroy(src_bitmap);
}

// Tests assign, from same size to same size.
// Setup:
//   - Source is 50x50, alternating lines between orange and blue for the top half.
//     The bottom half is a diagonal orange line over blue.
//     The left half is semi-transparent and the right half is completely opaque
//   - Dest is 100x100, white.
// Result:
//   - The top half will be alternating between dithered gray and black lines
//     The bottom half consists of a diagonal white line  on a black background
PBL_TEST(bitblt_palette_1bit, 2bit_palette_to_1bit_assign) {
  GBitmap *src_bitmap = get_gbitmap_from_pbi("test_bitblt_palette_1bit__2bit_palette_to_1bit.pbi");

  bitblt_bitmap_into_bitmap(&s_dest_bitmap, src_bitmap, GPointZero, GCompOpAssign, GColorWhite);
  pbl_test_assert(
      gbitmap_pbi_eq(&s_dest_bitmap, "test_bitblt_palette_1bit__2bit_palette_to_1bit-expect.pbi"));

  gbitmap_destroy(src_bitmap);
}

// Tests assign, from same size to same size.
// Setup:
//   - Source is 50x50, alternating lines between orange and blue for the top half.
//     The bottom half is a diagonal orange line over blue.
//     The left half is semi-transparent and the right half is completely opaque
//   - Dest is 100x100, white.
// Result:
//   - The top right half will be alternating between dithered gray and black lines
//     The bottom right half consists of a diagonal white line  on a black background
//     The left half will be completely white
PBL_TEST(bitblt_palette_1bit, 2bit_palette_to_1bit_set) {
  GBitmap *src_bitmap = get_gbitmap_from_pbi("test_bitblt_palette_1bit__2bit_palette_to_1bit.pbi");

  bitblt_bitmap_into_bitmap(&s_dest_bitmap, src_bitmap, GPointZero, GCompOpSet, GColorWhite);
  pbl_test_assert(gbitmap_pbi_eq(&s_dest_bitmap,
                                 "test_bitblt_palette_1bit__2bit_palette_to_1bit_set-expect.pbi"));

  gbitmap_destroy(src_bitmap);
}

// Tests assign, from same size to same size.
// Setup:
//   - Source is 50x50, alternating lines between orange and blue for the top half.
//     The bottom half is a diagonal orange line over blue.
//     The left half is semi-transparent and the right half is completely opaque
//   - Dest is 50x50, white.
// Result:
//   - The image described will be tiled in each of the four corners
//     The top right half will be alternating between dithered gray and black lines
//     The bottom right half consists of a diagonal white line  on a black background
//     The left half will be completely white
PBL_TEST(bitblt_palette_1bit, 2bit_palette_to_1bit_wrap) {
  GBitmap *src_bitmap = get_gbitmap_from_pbi("test_bitblt_palette_1bit__2bit_palette_to_1bit.pbi");

  bitblt_bitmap_into_bitmap_tiled(&s_dest_bitmap, src_bitmap, s_dest_bitmap.bounds, GPointZero,
                                  GCompOpAssign, GColorWhite);
  pbl_test_assert(gbitmap_pbi_eq(&s_dest_bitmap,
                                 "test_bitblt_palette_1bit__2bit_palette_to_1bit_wrap-expect.pbi"));

  gbitmap_destroy(src_bitmap);
}

// Tests assign, from same size to same size.
// Setup:
//   - Source is 50x50, alternating lines between orange and blue for the top half.
//     The bottom half is a diagonal orange line over blue.
//     The left half is semi-transparent and the right half is completely opaque
//   - Dest is 100x100, white.
// Result:
//   - The image described below will be at an offset of 20, 20
//     The top right half will be alternating between dithered gray and black lines
//     The bottom right half consists of a diagonal white line  on a black background
//     The left half will be completely white
PBL_TEST(bitblt_palette_1bit, 2bit_palette_to_1bit_offset) {
  GBitmap *src_bitmap = get_gbitmap_from_pbi("test_bitblt_palette_1bit__2bit_palette_to_1bit.pbi");

  bitblt_bitmap_into_bitmap(&s_dest_bitmap, src_bitmap, GPoint(20, 20), GCompOpAssign, GColorWhite);
  pbl_test_assert(gbitmap_pbi_eq(
      &s_dest_bitmap, "test_bitblt_palette_1bit__2bit_palette_to_1bit_offset-expect.pbi"));

  gbitmap_destroy(src_bitmap);
}

PBL_TEST(bitblt_palette_1bit, get_1bit_graphics_grayscale_pattern) {
  pbl_test_assert_eq(graphics_private_get_1bit_grayscale_pattern(GColorWhite, 0), 0xFFFFFFFF);
  pbl_test_assert_eq(graphics_private_get_1bit_grayscale_pattern(GColorWhite, 1), 0xFFFFFFFF);
  pbl_test_assert_eq(graphics_private_get_1bit_grayscale_pattern(GColorLightGray, 0), 0x55555555);
  pbl_test_assert_eq(graphics_private_get_1bit_grayscale_pattern(GColorLightGray, 1), 0xAAAAAAAA);
  pbl_test_assert_eq(graphics_private_get_1bit_grayscale_pattern(GColorDarkGray, 0), 0x55555555);
  pbl_test_assert_eq(graphics_private_get_1bit_grayscale_pattern(GColorDarkGray, 1), 0xAAAAAAAA);
  pbl_test_assert_eq(graphics_private_get_1bit_grayscale_pattern(GColorBlack, 0), 0x00000000);
  pbl_test_assert_eq(graphics_private_get_1bit_grayscale_pattern(GColorBlack, 1), 0x00000000);
}

PBL_TEST(bitblt_palette_1bit, prv_apply_tint_color) {
  GColor color = GColorBlack;
  GColor tinted_color = GColorBlack;
  prv_apply_tint_color(&color, GColorClear);
  pbl_test_assert_eq(color.argb, tinted_color.argb);
  tinted_color = GColorRed;
  prv_apply_tint_color(&color, GColorRed);
  pbl_test_assert_eq(color.argb, tinted_color.argb);
  tinted_color.a = 2;
  color.a = 2;
  prv_apply_tint_color(&color, GColorRed);
  pbl_test_assert_eq(color.argb, tinted_color.argb);
  tinted_color.a = 1;
  color.a = 1;
  prv_apply_tint_color(&color, GColorRed);
  pbl_test_assert_eq(color.argb, tinted_color.argb);
}
