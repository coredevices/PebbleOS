/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h"

#include <string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gbitmap_png.h>
#include <pebble/applib/graphics/graphics.h>

// Stubs
////////////////////////////////////

extern uint8_t prv_byte_reverse(uint8_t b);

PBL_TEST(palettized_conversion, test_byte_reverse) {
  pbl_test_assert(prv_byte_reverse(0b11110000) == 0b00001111);
  pbl_test_assert(prv_byte_reverse(0b10100101) == 0b10100101);
}

// Each of the following tests depend on a PNG being converted into 1-bit PBI,
// as well as loading in a b&w PNG, which internally will be converted to a
// 1-bit palettized image.
// The palettized PNG loaded in is to be used as the expected value

#define TEST_1BIT_FILE       TEST_PBI_FILE_FMT(1bit)
#define TEST_PALETTIZED_FILE TEST_PBI_FILE

PBL_TEST(palettized_conversion, create_palettized_from_1bit) {
  GBitmap *img_1bit = get_gbitmap_from_pbi(TEST_1BIT_FILE);
  pbl_test_assert(img_1bit);
  GBitmap *img_palettized = gbitmap_create_palettized_from_1bit(img_1bit);
  pbl_test_assert(img_palettized);

  gbitmap_pbi_eq(img_palettized, TEST_PALETTIZED_FILE);

  gbitmap_destroy(img_palettized);

  GRect test_bounds = GRect(3, 3, 46, 46);
  img_1bit->bounds = test_bounds;
  img_palettized = gbitmap_create_palettized_from_1bit(img_1bit);

  pbl_test_assert(gcolor_equal(img_palettized->palette[0], GColorBlack));
  pbl_test_assert(gcolor_equal(img_palettized->palette[1], GColorWhite));

  gbitmap_pbi_eq_with_bounds(img_palettized, TEST_PALETTIZED_FILE, &test_bounds);

  gbitmap_destroy(img_palettized);
  gbitmap_destroy(img_1bit);
}
