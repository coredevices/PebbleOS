/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/timezone.h>
#include <pbl/util/units.h>

#include <fake_rtc.h>
#include <pbl_test.h>
#include <pebble/services/time.h>

// 2026-07-01 12:00:00 UTC
#define SUMMER_UTC ((time_t)1782907200)
// 2026-01-15 12:00:00 UTC
#define WINTER_UTC ((time_t)1768478400)
// 2026-03-08 10:00:00 UTC / 2026-11-01 09:00:00 UTC (US DST transitions for -8h)
#define DST_START ((time_t)1772964000)
#define DST_END   ((time_t)1793523600)

static void prv_set_pacific(void) {
  const TimezoneInfo tz = {
    .tm_zone = "P*T",
    .dst_id = 1,
    .timezone_id = 1,
    .tm_gmtoff = -8 * PBL_SEC_PER_HOUR,
    .dst_start = DST_START,
    .dst_end = DST_END,
  };
  time_util_update_timezone(&tz, 0, 0);
}

PBL_TEST_SETUP(clock_time) {
  fake_rtc_init(0, SUMMER_UTC);
  prv_set_pacific();
}

PBL_TEST(clock_time, isdst) {
  pbl_test_assert(pbl_tz_is_dst(SUMMER_UTC));
  pbl_test_assert(!pbl_tz_is_dst(WINTER_UTC));
  pbl_test_assert(pbl_tz_is_dst(DST_START));
  pbl_test_assert(!pbl_tz_is_dst(DST_START - 1));
  pbl_test_assert(!pbl_tz_is_dst(DST_END));
}

PBL_TEST(clock_time, utc_to_local) {
  pbl_test_assert_eq(pbl_tz_utc_to_local(SUMMER_UTC), SUMMER_UTC - 7 * PBL_SEC_PER_HOUR);
  pbl_test_assert_eq(pbl_tz_utc_to_local(WINTER_UTC), WINTER_UTC - 8 * PBL_SEC_PER_HOUR);
  pbl_test_assert_eq(pbl_tz_local_to_utc(pbl_tz_utc_to_local(SUMMER_UTC)), SUMMER_UTC);
  pbl_test_assert_eq(pbl_tz_local_to_utc(pbl_tz_utc_to_local(WINTER_UTC)), WINTER_UTC);
}

PBL_TEST(clock_time, timezone_abbr) {
  char abbr[PBL_TZ_LEN];
  pbl_tz_abbr(abbr, SUMMER_UTC);
  pbl_test_assert_str_eq(abbr, "PDT");
  pbl_tz_abbr(abbr, WINTER_UTC);
  pbl_test_assert_str_eq(abbr, "PST");
}

PBL_TEST(clock_time, uk_abbr) {
  const TimezoneInfo tz = {
    .tm_zone = "B*T",
    .dst_start = DST_START,
    .dst_end = DST_END,
  };
  time_util_update_timezone(&tz, 0, 0);

  char abbr[PBL_TZ_LEN];
  pbl_tz_abbr(abbr, SUMMER_UTC);
  pbl_test_assert_str_eq(abbr, "BST");
  pbl_tz_abbr(abbr, WINTER_UTC);
  pbl_test_assert_str_eq(abbr, "GMT");
}

PBL_TEST(clock_time, lord_howe_half_hour_dst) {
  const TimezoneInfo tz = {
    .tm_zone = "LHST",
    .dst_id = DSTID_LORDHOWE,
    .tm_gmtoff = 10 * PBL_SEC_PER_HOUR + 30 * PBL_SEC_PER_MIN,
    .dst_start = DST_START,
    .dst_end = DST_END,
  };
  time_util_update_timezone(&tz, 0, 0);
  pbl_test_assert_eq(pbl_tz_dst_offset(), PBL_SEC_PER_HOUR / 2);
  pbl_test_assert_eq(pbl_tz_utc_to_local(SUMMER_UTC), SUMMER_UTC + 11 * PBL_SEC_PER_HOUR);
}

PBL_TEST(clock_time, localtime) {
  const time_t t = SUMMER_UTC;
  struct pbl_tm tm;
  pbl_test_assert(pbl_localtime_r(&t, &tm) == &tm);
  pbl_test_assert_eq(tm.tm_year, 126);
  pbl_test_assert_eq(tm.tm_mon, 6);
  pbl_test_assert_eq(tm.tm_mday, 1);
  pbl_test_assert_eq(tm.tm_hour, 5);
  pbl_test_assert_eq(tm.tm_isdst, 1);
  pbl_test_assert_eq(tm.tm_gmtoff, -7 * PBL_SEC_PER_HOUR);
  pbl_test_assert_str_eq(tm.tm_zone, "PDT");
}

PBL_TEST(clock_time, day_helpers) {
  pbl_test_assert_eq(time_util_get_minute_of_day(SUMMER_UTC), 5 * PBL_MIN_PER_HOUR);
  pbl_test_assert_eq(time_util_get_day_in_week(SUMMER_UTC), PBL_WEDNESDAY);
  pbl_test_assert_eq(time_util_get_midnight_of(SUMMER_UTC), SUMMER_UTC - 5 * PBL_SEC_PER_HOUR);
  pbl_test_assert_eq(time_start_of_today(), SUMMER_UTC - 5 * PBL_SEC_PER_HOUR);
  pbl_test_assert(time_util_range_spans_day(SUMMER_UTC - PBL_SEC_PER_HOUR,
                                            SUMMER_UTC + PBL_SEC_PER_DAY, SUMMER_UTC));
  pbl_test_assert(
      !time_util_range_spans_day(SUMMER_UTC, SUMMER_UTC + PBL_SEC_PER_HOUR, SUMMER_UTC));
}
