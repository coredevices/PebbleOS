/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/ratio.h>

#include <pbl_test.h>

PBL_TEST(ratio, to_percent) {
  pbl_test_assert_eq(pbl_ratio32_to_percent(0), 0);
  pbl_test_assert_eq(pbl_ratio32_to_percent(PBL_RATIO32_MAX / 2), 49);
  pbl_test_assert_eq(pbl_ratio32_to_percent(PBL_RATIO32_MAX), 100);
}

PBL_TEST(ratio, from_percent) {
  pbl_test_assert_eq(pbl_ratio32_from_percent(0), 1);
  pbl_test_assert_eq(pbl_ratio32_from_percent(50), 32768);
  pbl_test_assert_eq(pbl_ratio32_from_percent(100), PBL_RATIO32_MAX + 1);
}

PBL_TEST(ratio, round_trip) {
  for (uint32_t percent = 0; percent <= 100; percent++) {
    pbl_test_assert_eq(pbl_ratio32_to_percent(pbl_ratio32_from_percent(percent)), percent);
  }
}
