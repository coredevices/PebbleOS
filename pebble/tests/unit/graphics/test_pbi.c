/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "util.h"

#include <stdio.h>
#include <string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>

// Stubs
////////////////////////////////////

// Tests
////////////////////////////////////

// Reference PNGs reside in "pebble/tests/unit/support/test_images/"
// and are created at build time, with the test PBI file generated
// by bitmapgen.py from the reference PNG copied to TEST_IMAGES_PATH
// covers 1,2,4,8 bit palettized
// covers 1,2,4,8 bit palettized with transparency

// Tests 1-bit red&white palettized PBI loading into gbitmap
// Result:
//   - gbitmap matches platform loaded PBI
PBL_TEST(pbi, color_1_bit) {
  GBitmap *bitmap = setup_pbi_test(TEST_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}

// Tests 2-bit palettized PBI loading into gbitmap
// Result:
//   - gbitmap matches platform loaded PBI
PBL_TEST(pbi, color_2_bit) {
  GBitmap *bitmap = setup_pbi_test(TEST_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}

// Tests 4-bit palettized PBI loading into gbitmap
// Result:
//   - gbitmap matches platform loaded PBI
PBL_TEST(pbi, color_4_bit) {
  GBitmap *bitmap = setup_pbi_test(TEST_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}

// Tests 8-bit color PBI loading into gbitmap
// Result:
//   - gbitmap matches platform loaded PBI
PBL_TEST(pbi, color_8_bit) {
  GBitmap *bitmap = setup_pbi_test(TEST_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}

// Tests 1-bit transparent palettized PBI loading into gbitmap
// Result:
//   - gbitmap matches platform loaded PBI
PBL_TEST(pbi, color_1_bit_transparent) {
  GBitmap *bitmap = setup_pbi_test(TEST_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}

// Tests 2-bit transparent palettized PBI loading into gbitmap
// Result:
//   - gbitmap matches platform loaded PBI
PBL_TEST(pbi, color_2_bit_transparent) {
  GBitmap *bitmap = setup_pbi_test(TEST_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}

// Tests 4-bit transparent palettized PBI loading into gbitmap
// Result:
//   - gbitmap matches platform loaded PBI
PBL_TEST(pbi, color_4_bit_transparent) {
  GBitmap *bitmap = setup_pbi_test(TEST_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}

// Tests 8-bit transparent PBI loading into gbitmap
// Result:
//   - gbitmap matches platform loaded PBI
PBL_TEST(pbi, color_8_bit_transparent) {
  GBitmap *bitmap = setup_pbi_test(TEST_PBI_FILE);
  pbl_test_assert(gbitmap_pbi_eq(bitmap, TEST_PBI_FILE));
}
