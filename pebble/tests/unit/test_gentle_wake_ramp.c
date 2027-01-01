/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/services/vibes/gentle_wake_ramp.h>

PBL_TEST_SETUP(gentle_wake_ramp) {
}

PBL_TEST_TEARDOWN(gentle_wake_ramp) {
}

PBL_TEST(gentle_wake_ramp, starts_gentle_and_ends_at_full_strength) {
  pbl_test_assert_eq(gentle_wake_ramp_get_percent(0), GENTLE_WAKE_RAMP_START_PERCENT);
  pbl_test_assert_eq(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S), 100);
}

PBL_TEST(gentle_wake_ramp, strength_never_drops) {
  for (unsigned int elapsed = 1; elapsed <= ALARM_GENTLE_WAKE_RAMP_S; elapsed++) {
    pbl_test_assert_ge(gentle_wake_ramp_get_percent(elapsed),
                       gentle_wake_ramp_get_percent(elapsed - 1));
  }
}

PBL_TEST(gentle_wake_ramp, reaches_full_strength_at_the_end_of_the_ramp) {
  pbl_test_assert_lt(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S - 1), 100);
  pbl_test_assert_eq(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S), 100);
}

PBL_TEST(gentle_wake_ramp, stays_at_full_strength_past_the_end_of_the_ramp) {
  pbl_test_assert_eq(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S + 1), 100);
  pbl_test_assert_eq(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S * 10), 100);
}

// The alarm rings for ten minutes; the ramp is only the start of that.
PBL_TEST(gentle_wake_ramp, ramp_is_shorter_than_the_alarm) {
  pbl_test_assert_lt(ALARM_GENTLE_WAKE_RAMP_S, 10 * 60);
}
