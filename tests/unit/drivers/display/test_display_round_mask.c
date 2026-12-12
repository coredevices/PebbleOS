/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/drivers/display/driver.h>

#include <pbl_test.h>

PBL_TEST(display_round_mask, square_is_a_circle) {
  uint8_t mask[130];

  pbl_display_round_mask_circle(mask, 260, 260);

  pbl_test_assert_eq(mask[0], 119);
  pbl_test_assert_eq(mask[129], 0);
  for (int y = 1; y < 130; y++) {
    pbl_test_assert(mask[y] <= mask[y - 1]);
  }
}

PBL_TEST(display_round_mask, hides_pixels_with_centers_outside) {
  uint8_t mask[4];

  pbl_display_round_mask_circle(mask, 8, 8);

  // Rows at 3.5, 2.5, 1.5 and 0.5 from the middle, of a circle of radius 4
  pbl_test_assert_eq(mask[0], 2);
  pbl_test_assert_eq(mask[1], 1);
  pbl_test_assert_eq(mask[2], 0);
  pbl_test_assert_eq(mask[3], 0);
}

PBL_TEST(display_round_mask, not_square_is_an_ellipse) {
  uint8_t wide[50];
  uint8_t tall[100];

  pbl_display_round_mask_circle(wide, 200, 100);
  pbl_display_round_mask_circle(tall, 100, 200);

  pbl_test_assert_eq(wide[49], 0);
  pbl_test_assert_eq(tall[99], 0);
  pbl_test_assert(wide[0] > tall[0]);
}
