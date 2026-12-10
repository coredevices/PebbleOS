/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <clar.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/services/vibes/gentle_wake_ramp.h>

void test_gentle_wake_ramp__initialize(void) {
}

void test_gentle_wake_ramp__cleanup(void) {
}

void test_gentle_wake_ramp__starts_gentle_and_ends_at_full_strength(void) {
  cl_assert_equal_i(gentle_wake_ramp_get_percent(0), GENTLE_WAKE_RAMP_START_PERCENT);
  cl_assert_equal_i(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S), 100);
}

void test_gentle_wake_ramp__strength_never_drops(void) {
  for (unsigned int elapsed = 1; elapsed <= ALARM_GENTLE_WAKE_RAMP_S; elapsed++) {
    cl_assert(gentle_wake_ramp_get_percent(elapsed) >= gentle_wake_ramp_get_percent(elapsed - 1));
  }
}

void test_gentle_wake_ramp__reaches_full_strength_at_the_end_of_the_ramp(void) {
  cl_assert(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S - 1) < 100);
  cl_assert_equal_i(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S), 100);
}

void test_gentle_wake_ramp__stays_at_full_strength_past_the_end_of_the_ramp(void) {
  cl_assert_equal_i(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S + 1), 100);
  cl_assert_equal_i(gentle_wake_ramp_get_percent(ALARM_GENTLE_WAKE_RAMP_S * 10), 100);
}

// The alarm rings for ten minutes; the ramp is only the start of that.
void test_gentle_wake_ramp__ramp_is_shorter_than_the_alarm(void) {
  cl_assert(ALARM_GENTLE_WAKE_RAMP_S < 10 * 60);
}
