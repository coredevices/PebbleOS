/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/drivers/display/driver.h>

#include <clar.h>

void test_display_round_mask__square_is_a_circle(void) {
  uint8_t mask[130];

  pbl_display_round_mask_circle(mask, 260, 260);

  cl_assert_equal_i(mask[0], 119);
  cl_assert_equal_i(mask[129], 0);
  for (int y = 1; y < 130; y++) {
    cl_assert(mask[y] <= mask[y - 1]);
  }
}

void test_display_round_mask__hides_pixels_with_centers_outside(void) {
  uint8_t mask[4];

  pbl_display_round_mask_circle(mask, 8, 8);

  // Rows at 3.5, 2.5, 1.5 and 0.5 from the middle, of a circle of radius 4
  cl_assert_equal_i(mask[0], 2);
  cl_assert_equal_i(mask[1], 1);
  cl_assert_equal_i(mask[2], 0);
  cl_assert_equal_i(mask[3], 0);
}

void test_display_round_mask__not_square_is_an_ellipse(void) {
  uint8_t wide[50];
  uint8_t tall[100];

  pbl_display_round_mask_circle(wide, 200, 100);
  pbl_display_round_mask_circle(tall, 100, 200);

  cl_assert_equal_i(wide[49], 0);
  cl_assert_equal_i(tall[99], 0);
  cl_assert(wide[0] > tall[0]);
}
