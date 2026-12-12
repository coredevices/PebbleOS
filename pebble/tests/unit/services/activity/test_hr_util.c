/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/services/activity/hr_util.h>

PBL_TEST_SETUP(hr_util) {
}

PBL_TEST_TEARDOWN(hr_util) {
}

// ---------------------------------------------------------------------------------------
PBL_TEST(hr_util, get_hr_zone) {
  // Test some BPM values below the min_hr
  pbl_test_assert_eq(hr_util_get_hr_zone(20), HRZone_Zone0);
  pbl_test_assert_eq(hr_util_get_hr_zone(40), HRZone_Zone0);
  pbl_test_assert_eq(hr_util_get_hr_zone(60), HRZone_Zone0);

  // Test some valid BPM values
  pbl_test_assert_eq(hr_util_get_hr_zone(80), HRZone_Zone0);
  pbl_test_assert_eq(hr_util_get_hr_zone(100), HRZone_Zone0);
  pbl_test_assert_eq(hr_util_get_hr_zone(120), HRZone_Zone0);
  pbl_test_assert_eq(hr_util_get_hr_zone(140), HRZone_Zone1);
  pbl_test_assert_eq(hr_util_get_hr_zone(160), HRZone_Zone2);
  pbl_test_assert_eq(hr_util_get_hr_zone(180), HRZone_Zone3);

  // Test some BPM values above the max_hr
  pbl_test_assert_eq(hr_util_get_hr_zone(200), HRZone_Zone3);
  pbl_test_assert_eq(hr_util_get_hr_zone(220), HRZone_Zone3);
  pbl_test_assert_eq(hr_util_get_hr_zone(240), HRZone_Zone3);
}

PBL_TEST(hr_util, is_elevated) {
  pbl_test_assert(!hr_util_is_elevated(60));
  pbl_test_assert(!hr_util_is_elevated(80));
  pbl_test_assert(!hr_util_is_elevated(99));

  pbl_test_assert(hr_util_is_elevated(100));
  pbl_test_assert(hr_util_is_elevated(120));
  pbl_test_assert(hr_util_is_elevated(240));
}
