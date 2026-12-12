/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/graphics/raw_image.h>

// Make sure that row stride, bit depth is all being used correctly.
// Really, these are just some simple cases and sanity checks.
PBL_TEST(raw_image, raw_image_get_value_for_bitdepth) {
  uint8_t test0[] = {0b11000000};
  uint8_t test1[] = {0, 0, 0, 0b11000000, 0};
  uint8_t test2[] = {0b11000000, 0b00110000, 0b00001100, 0b00000011};

  pbl_test_assert(raw_image_get_value_for_bitdepth(test0, 0, 0, 1, 1) == 1);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test0, 7, 0, 1, 1) == 0);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test0, 0, 0, 1, 2) == 3);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test0, 0, 0, 1, 4) == 12);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test0, 0, 0, 1, 8) == 192);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test0, 0, 0, 1, 1) == 1);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test0, 1, 0, 1, 1) == 1);

  pbl_test_assert(raw_image_get_value_for_bitdepth(test1, 0, 3, 1, 2) == 3);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test1, 0, 3, 1, 1) == 1);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test1, 0, 3, 1, 4) == 12);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test1, 0, 3, 1, 8) == 192);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test1, 4, 1, 2, 2) == 3);

  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 5, 2, 1, 1) == 1);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 6, 2, 1, 1) == 0);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 5, 0, 2, 2) == 3);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 5, 0, 2, 2) == 3);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 1, 1, 2, 8) == 3);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 0, 1, 3, 8) == 3);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 1, 1, 1, 2) == 3);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 0, 1, 1, 4) == 3);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 1, 1, 2, 4) == 12);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 0, 1, 1, 8) == 48);
  pbl_test_assert(raw_image_get_value_for_bitdepth(test2, 3, 0, 4, 8) == 3);
}
