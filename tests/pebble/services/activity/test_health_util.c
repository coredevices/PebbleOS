/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <clar.h>
#include <pebble/services/activity/health_util.h>
#include <shell/prefs.h>

UnitsDistance shell_prefs_get_units_distance(void) {
  return UnitsDistance_Miles;
}

void test_health_util__pace(void) {
  cl_assert_equal_i(health_util_get_pace(29, 4800), 10);   // rounds up
  cl_assert_equal_i(health_util_get_pace(10, 800), 20);    // less than a mile
  cl_assert_equal_i(health_util_get_pace(820, 262400), 5); // many miles / long distance
}
