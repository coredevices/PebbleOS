/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/timezone.h>
#include <pbl/util/units.h>

#include <clar.h>

// 2026-07-01 12:00:00 UTC
#define SUMMER_UTC ((time_t)1782907200)
// 2026-01-15 12:00:00 UTC
#define WINTER_UTC ((time_t)1768478400)
// 2026-03-08 10:00:00 UTC
#define DST_START ((time_t)1772964000)
// 2026-11-01 09:00:00 UTC
#define DST_END ((time_t)1793523600)
// 2025-03-09 10:00:00 UTC
#define PREV_DST_START ((time_t)1741514400)
// 2025-11-02 09:00:00 UTC
#define PREV_DST_END ((time_t)1762074000)

void test_timezone__initialize(void) {
  const struct pbl_tz tz = {
    .std_abbr = "PST",
    .dst_abbr = "PDT",
    .gmtoff = -8 * PBL_SEC_PER_HOUR,
    .dst_offset = PBL_SEC_PER_HOUR,
    .dst_start = DST_START,
    .dst_end = DST_END,
    .prev_dst_start = PREV_DST_START,
    .prev_dst_end = PREV_DST_END,
  };
  pbl_tz_set(&tz);
}

void test_timezone__getters(void) {
  cl_assert_equal_i(pbl_tz_gmtoff(), -8 * PBL_SEC_PER_HOUR);
  cl_assert_equal_i(pbl_tz_dst_offset(), PBL_SEC_PER_HOUR);
  cl_assert_equal_i(pbl_tz_dst_start(), DST_START);
}

void test_timezone__is_dst(void) {
  cl_assert(pbl_tz_is_dst(SUMMER_UTC));
  cl_assert(!pbl_tz_is_dst(WINTER_UTC));
  cl_assert(pbl_tz_is_dst(DST_START));
  cl_assert(!pbl_tz_is_dst(DST_START - 1));
  cl_assert(!pbl_tz_is_dst(DST_END));
  cl_assert(pbl_tz_is_dst(PREV_DST_START));
  cl_assert(!pbl_tz_is_dst(PREV_DST_END));
}

void test_timezone__no_dst(void) {
  pbl_tz_set(&(struct pbl_tz){.std_abbr = "UTC", .dst_abbr = "UTC"});
  cl_assert(!pbl_tz_is_dst(SUMMER_UTC));
  cl_assert_equal_i(pbl_tz_utc_to_local(SUMMER_UTC), SUMMER_UTC);
}

void test_timezone__conversions(void) {
  cl_assert_equal_i(pbl_tz_utc_to_local(SUMMER_UTC), SUMMER_UTC - 7 * PBL_SEC_PER_HOUR);
  cl_assert_equal_i(pbl_tz_utc_to_local(WINTER_UTC), WINTER_UTC - 8 * PBL_SEC_PER_HOUR);
  cl_assert_equal_i(pbl_tz_local_to_utc(pbl_tz_utc_to_local(SUMMER_UTC)), SUMMER_UTC);
  cl_assert_equal_i(pbl_tz_local_to_utc(pbl_tz_utc_to_local(WINTER_UTC)), WINTER_UTC);
}

void test_timezone__abbr(void) {
  char abbr[PBL_TZ_LEN];
  pbl_tz_abbr(abbr, SUMMER_UTC);
  cl_assert_equal_s(abbr, "PDT");
  pbl_tz_abbr(abbr, WINTER_UTC);
  cl_assert_equal_s(abbr, "PST");
}

void test_timezone__localtime(void) {
  const time_t t = SUMMER_UTC;
  struct pbl_tm tm;
  cl_assert(pbl_localtime_r(&t, &tm) == &tm);
  cl_assert_equal_i(tm.tm_year, 126);
  cl_assert_equal_i(tm.tm_mon, 6);
  cl_assert_equal_i(tm.tm_mday, 1);
  cl_assert_equal_i(tm.tm_hour, 5);
  cl_assert_equal_i(tm.tm_isdst, 1);
  cl_assert_equal_i(tm.tm_gmtoff, -7 * PBL_SEC_PER_HOUR);
  cl_assert_equal_s(tm.tm_zone, "PDT");
}
