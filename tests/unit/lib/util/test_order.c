/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/util/order.h>

#include <pbl_test.h>

PBL_TEST(order, uint32_comparator) {
  uint32_t a = 1;
  uint32_t b = 2;
  uint32_t max = UINT32_MAX;

  pbl_test_assert_eq(uint32_comparator(&a, &b), 1);
  pbl_test_assert_eq(uint32_comparator(&b, &a), -1);
  pbl_test_assert_eq(uint32_comparator(&a, &a), 0);
  // Unsigned: no wrap through a subtraction.
  pbl_test_assert_eq(uint32_comparator(&max, &a), -1);
  pbl_test_assert_eq(uint32_comparator(&a, &max), 1);
}
