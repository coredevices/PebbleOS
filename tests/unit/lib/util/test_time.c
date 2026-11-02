/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <limits.h>

#include <pbl/util/time.h>
#include <pbl/util/units.h>

#include <pbl_test.h>

PBL_TEST(time, split_seconds) {
  uint32_t day, hour, minute, second;

  pbl_time_split_seconds(1, &day, &hour, &minute, &second);
  pbl_test_assert_eq(day, 0);
  pbl_test_assert_eq(hour, 0);
  pbl_test_assert_eq(minute, 0);
  pbl_test_assert_eq(second, 1);

  pbl_time_split_seconds(61, &day, &hour, &minute, &second);
  pbl_test_assert_eq(day, 0);
  pbl_test_assert_eq(hour, 0);
  pbl_test_assert_eq(minute, 1);
  pbl_test_assert_eq(second, 1);

  pbl_time_split_seconds(3 * PBL_SEC_PER_DAY, &day, &hour, &minute, &second);
  pbl_test_assert_eq(day, 3);
  pbl_test_assert_eq(hour, 0);
  pbl_test_assert_eq(minute, 0);
  pbl_test_assert_eq(second, 0);

  pbl_time_split_seconds((3 * PBL_SEC_PER_DAY) + (2 * PBL_SEC_PER_HOUR) + (4 * PBL_SEC_PER_MIN) + 5,
                         &day, &hour, &minute, &second);
  pbl_test_assert_eq(day, 3);
  pbl_test_assert_eq(hour, 2);
  pbl_test_assert_eq(minute, 4);
  pbl_test_assert_eq(second, 5);
}

PBL_TEST(time, leap_year) {
  pbl_test_assert(pbl_time_is_leap_year(2024));
  pbl_test_assert(pbl_time_is_leap_year(2000));
  pbl_test_assert(!pbl_time_is_leap_year(1900));
  pbl_test_assert(!pbl_time_is_leap_year(2100));
  pbl_test_assert(!pbl_time_is_leap_year(2026));
}

PBL_TEST(time, days_in_month) {
  const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  for (int month = 1; month <= 12; month++) {
    pbl_test_assert_eq(pbl_time_days_in_month(month, false), days[month - 1]);
    pbl_test_assert_eq(pbl_time_days_in_month(month, true), days[month - 1] + (month == 2));
  }
}

PBL_TEST(time, display_hour) {
  pbl_test_assert_eq(pbl_time_display_hour(0, true), 0);
  pbl_test_assert_eq(pbl_time_display_hour(13, true), 13);
  pbl_test_assert_eq(pbl_time_display_hour(0, false), 12);
  pbl_test_assert_eq(pbl_time_display_hour(1, false), 1);
  pbl_test_assert_eq(pbl_time_display_hour(12, false), 12);
  pbl_test_assert_eq(pbl_time_display_hour(23, false), 11);
}

PBL_TEST(time, minute_of_day_adjust) {
  pbl_test_assert_eq(pbl_time_minute_of_day_adjust(10, 5), 15);
  pbl_test_assert_eq(pbl_time_minute_of_day_adjust(10, -20), PBL_MIN_PER_DAY - 10);
  pbl_test_assert_eq(pbl_time_minute_of_day_adjust(PBL_MIN_PER_DAY - 1, 2), 1);
}

PBL_TEST(time, weekday) {
  pbl_test_assert(pbl_time_is_weekday(PBL_MONDAY));
  pbl_test_assert(pbl_time_is_weekday(PBL_FRIDAY));
  pbl_test_assert(!pbl_time_is_weekday(PBL_SATURDAY));
  pbl_test_assert(pbl_time_is_weekend(PBL_SUNDAY));
  pbl_test_assert(pbl_time_is_weekend(PBL_SATURDAY));
  pbl_test_assert(!pbl_time_is_weekend(PBL_WEDNESDAY));
}

static void prv_assert_breakdown(time_t t, int year, int mon, int mday, int hour, int min, int sec,
                                 int wday, int yday) {
  struct pbl_tm tm = {};
  pbl_time_breakdown(t, &tm);
  pbl_test_assert_eq(tm.tm_year, year - PBL_TM_YEAR_ORIGIN);
  pbl_test_assert_eq(tm.tm_mon, mon);
  pbl_test_assert_eq(tm.tm_mday, mday);
  pbl_test_assert_eq(tm.tm_hour, hour);
  pbl_test_assert_eq(tm.tm_min, min);
  pbl_test_assert_eq(tm.tm_sec, sec);
  pbl_test_assert_eq(tm.tm_wday, wday);
  pbl_test_assert_eq(tm.tm_yday, yday);
}

PBL_TEST(time, breakdown) {
  prv_assert_breakdown(0, 1970, 0, 1, 0, 0, 0, PBL_THURSDAY, 0);
  prv_assert_breakdown(951782400, 2000, 1, 29, 0, 0, 0, PBL_TUESDAY, 59);
  prv_assert_breakdown(1735689599, 2024, 11, 31, 23, 59, 59, PBL_TUESDAY, 365);
  prv_assert_breakdown(1790870400, 2026, 9, 1, 16, 0, 0, PBL_THURSDAY, 273);
  prv_assert_breakdown(-1, 1969, 11, 31, 23, 59, 59, PBL_WEDNESDAY, 364);
}

PBL_TEST(time, breakdown_far_times) {
  if (sizeof(time_t) <= 4) {
    return;
  }
  prv_assert_breakdown((time_t)253402300799LL, 9999, 11, 31, 23, 59, 59, PBL_FRIDAY, 364);
  prv_assert_breakdown((time_t)-11676096000LL, 1600, 0, 1, 0, 0, 0, PBL_SATURDAY, 0);
  prv_assert_breakdown((time_t)-62135596800LL, 1, 0, 1, 0, 0, 0, PBL_MONDAY, 0);

  // Years an int can't hold are clamped, without walking there year by year
  struct pbl_tm tm = {};
  pbl_time_breakdown((time_t)INT64_MAX, &tm);
  pbl_test_assert_eq(tm.tm_year, INT_MAX);
  pbl_time_breakdown((time_t)INT64_MIN, &tm);
  pbl_test_assert_eq(tm.tm_year, INT_MIN);
}

PBL_TEST(time, breakdown_keeps_zone_fields) {
  struct pbl_tm tm = {.tm_isdst = 1, .tm_gmtoff = 3600, .tm_zone = "CET"};
  pbl_time_breakdown(0, &tm);
  pbl_test_assert_eq(tm.tm_isdst, 1);
  pbl_test_assert_eq(tm.tm_gmtoff, 3600);
  pbl_test_assert_str_eq(tm.tm_zone, "CET");
}

PBL_TEST(time, time32_round_trip) {
  pbl_test_assert_eq(pbl_time_to_time32(0), 0);
  pbl_test_assert_eq(pbl_time_to_time32(INT32_MAX), INT32_MAX);
  pbl_test_assert_eq(pbl_time_to_time32(-1), -1);
  pbl_test_assert_eq(pbl_time_to_time32((time_t)INT32_MAX + 1), INT32_MIN);
}

PBL_TEST(time, time32_sign_extends_before_2038) {
  const time_t now = 1790870400;
  pbl_test_assert(pbl_time_from_time32(0, now) == 0);
  pbl_test_assert(pbl_time_from_time32(-1, now) == -1);
  pbl_test_assert(pbl_time_from_time32(INT32_MIN, now) == INT32_MIN);
  pbl_test_assert(pbl_time_from_time32(INT32_MAX, now) == INT32_MAX);
  pbl_test_assert(pbl_time_from_time32(INT32_MAX, INT32_MAX) == INT32_MAX);
}

PBL_TEST(time, time32_closest_after_2038) {
  if (sizeof(time_t) < 8) {
    return;
  }
  const time_t now = (time_t)INT32_MAX + 1000;
  // time() after the wrap comes back as now.
  pbl_test_assert(pbl_time_from_time32(pbl_time_to_time32(now), now) == now);
  // A minute ago, before the wrap.
  pbl_test_assert(pbl_time_from_time32(INT32_MAX - 60, now) == (time_t)INT32_MAX - 60);
  // A day ahead.
  pbl_test_assert(pbl_time_from_time32(pbl_time_to_time32(now + 86400), now) == now + 86400);
  // Far past 2106.
  const time_t later = (time_t)5000000000LL;
  pbl_test_assert(pbl_time_from_time32(pbl_time_to_time32(later - 3600), later) == later - 3600);
}

PBL_TEST(time, low32_closest_before_2038) {
  if (sizeof(time_t) < 8) {
    return;
  }
  const time_t now = (time_t)INT32_MAX - 86400;
  // A reminder a month ahead, past 2038, is not sign extended into 1901.
  const time_t ahead = now + 31 * 86400;
  pbl_test_assert(pbl_time_from_low32((uint32_t)ahead, now) == ahead);
  // Recent past and now.
  pbl_test_assert(pbl_time_from_low32((uint32_t)(now - 3600), now) == now - 3600);
  pbl_test_assert(pbl_time_from_low32((uint32_t)now, now) == now);
  // Same as pbl_time_from_time32() after 2038.
  const time_t later = (time_t)5000000000LL;
  pbl_test_assert(pbl_time_from_low32((uint32_t)(later + 60), later) == later + 60);
}

PBL_TEST(time, low32_edges) {
  if (sizeof(time_t) < 8) {
    return;
  }
  // A 2^31 tie resolves to the past.
  const time_t now = 1700000000;
  pbl_test_assert(pbl_time_from_low32((uint32_t)(now + (1LL << 31)), now) == now - (1LL << 31));
  pbl_test_assert(pbl_time_from_low32((uint32_t)(now - (1LL << 31)), now) == now - (1LL << 31));
  pbl_test_assert(pbl_time_from_low32((uint32_t)(now + (1LL << 31) - 1), now) ==
                  now + (1LL << 31) - 1);
  // 0 is not a sentinel: past 2038 it is 2106.
  pbl_test_assert(pbl_time_from_low32(0, now) == 0);
  pbl_test_assert(pbl_time_from_low32(0, (time_t)INT32_MAX + 86400) == (time_t)1LL << 32);
}
