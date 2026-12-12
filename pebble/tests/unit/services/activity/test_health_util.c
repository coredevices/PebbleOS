/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/services/activity/health_util.h>
#include <pebble/shell/prefs.h>

UnitsDistance shell_prefs_get_units_distance(void) {
  return UnitsDistance_Miles;
}

PBL_TEST(health_util, pace) {
  pbl_test_assert_eq(health_util_get_pace(29, 4800), 10);   // rounds up
  pbl_test_assert_eq(health_util_get_pace(10, 800), 20);    // less than a mile
  pbl_test_assert_eq(health_util_get_pace(820, 262400), 5); // many miles / long distance
}
