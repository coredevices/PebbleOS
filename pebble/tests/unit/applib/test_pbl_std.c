/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <applib/app_time32.h>
#include <fake_rtc.h>
#include <pbl_test.h>
#include <pebble/applib/pbl_std/locale.h>
#include <pebble/applib/pbl_std/pbl_std.h>

// Stubs
//////////////////////////////////////////////////////////
#include <string.h>

#include <pbl/kernel/timezone.h>

#include <pebble/services/time.h>

// Overrides
//////////////////////////////////////////////////////////
void sys_get_time_ms(time_t *t, uint16_t *out_ms) {
}

time_t sys_time_utc_to_local(time_t t) {
  return t;
}

size_t localized_strftime(char *s, size_t maxsize, const char *format, const struct pbl_tm *tim_p,
                          char *locale) {
  return 0;
}

const char *get_timezone_abbr(void) {
  static const char s_timezone_abbr[] = "A";
  return s_timezone_abbr;
}

static int32_t s_gmtoffset;
static int32_t s_dstoffset;
static bool s_expects_legacy_tm_gmtoff;

int32_t pbl_tz_gmtoff(void) {
  return s_gmtoffset;
}
int32_t pbl_tz_dst_offset(void) {
  return s_dstoffset;
}

bool process_manager_expects_legacy_tm_gmtoff(void) {
  return s_expects_legacy_tm_gmtoff;
}

void sys_copy_timezone_abbr(char *timezone_abbr, time_t time) {
  const char *sys_tz = get_timezone_abbr();
  strncpy(timezone_abbr, sys_tz, PBL_TZ_LEN);
}

struct pbl_tm *sys_gmtime_r(const time_t *timep, struct pbl_tm *result) {
  return pbl_gmtime_r(timep, result);
}

struct pbl_tm *sys_localtime_r(const time_t *timep, struct pbl_tm *result) {
  return pbl_gmtime_r(timep, result);
}

// Tests
////////////////////////////////////

PBL_TEST_TEARDOWN(pbl_std) {
  s_gmtoffset = 0;
  s_dstoffset = 0;
  s_expects_legacy_tm_gmtoff = false;
}

PBL_TEST(pbl_std, get_id) {
  const int STR_SIZE = 100;
  char str[STR_SIZE];

  // This is the message we should get back if we try and use floating point
  const char *fp_msg = "floating point not supported in snprintf";

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "%", 1); // Make sure we don't barf if no type
  pbl_test_assert_str_eq(str, "");
  pbl_snprintf(str, STR_SIZE, "%%", 1);
  pbl_test_assert_str_eq(str, "%");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "%f", 1.0);
  pbl_test_assert_str_eq(str, fp_msg);

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "%s%f%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "%s%d%s", "a", 1, "b");
  pbl_test_assert_str_eq(str, "a1b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc%s %0.1f%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc%s %d%s", "a", 42, "b");
  pbl_test_assert_str_eq(str, "abca 42b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc %3g", 1.0);
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc %3d", 42);
  pbl_test_assert_str_eq(str, "abc  42");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "%d %0.12G%s", 4, 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "%d %td%s", 4, 42, "b");
  pbl_test_assert_str_eq(str, "4 42b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "ab%%c % E zz", 1.0);
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "ab%%c % d zz", 42);
  pbl_test_assert_str_eq(str, "ab%c  42 zz");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc %-5e%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc %-5d%s", 42, "b");
  pbl_test_assert_str_eq(str, "abc 42   b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc %+f%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc %+d%s", 42, "b");
  pbl_test_assert_str_eq(str, "abc +42b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc %lf%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc %ld%s", 42, "b");
  pbl_test_assert_str_eq(str, "abc 42b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc %Lf%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc %Ld%s", 42, "b");
  pbl_test_assert_str_eq(str, "abc 42b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc %hf%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc %hd%s", 42, "b");
  pbl_test_assert_str_eq(str, "abc 42b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc %a%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc %jd%s", 42, "b");
  pbl_test_assert_str_eq(str, "abc 42b");

  //----------------------------------------------------
  pbl_snprintf(str, STR_SIZE, "abc %A%s", "a", 1.0, "b");
  pbl_test_assert_str_eq(str, fp_msg);
  pbl_snprintf(str, STR_SIZE, "abc %zd%s", 42, "b");
  pbl_test_assert_str_eq(str, "abc 42b");
}

PBL_TEST(pbl_std, verify_memcpy_handles_bogus_parameters) {
  uint8_t from = 1;
  uint8_t to;

  // Make sure a normal copy works
  pbl_memcpy(&to, &from, sizeof(from));
  pbl_test_assert_eq(to, 1);

  // Make sure a copy with a negative size is a no-op.
  to = 0;
  pbl_memcpy(&to, &from, -sizeof(from));
  pbl_test_assert_eq(to, 0);
}

PBL_TEST(pbl_std, verify_difftime_double_conversion) {
  // Can only test positive diffs because of 64 bit vs 32 bit time_t
  pbl_test_assert(pbl_override_difftime(30, 10) == 20);
  pbl_test_assert(pbl_override_difftime(22222222, 1) == 22222222 - 1);
  pbl_test_assert(pbl_override_difftime(0, 0) == 0);
  pbl_test_assert(pbl_override_difftime(1, 0) == 1);
  if (sizeof(time_t) > 4) {
    // Differences past what 64 signed bits hold
    const time_t two_62 = (time_t)1 << 62;
    pbl_test_assert(pbl_override_difftime(two_62, -two_62) == 9223372036854775808.0);
    pbl_test_assert(pbl_override_difftime(-two_62, two_62) == -9223372036854775808.0);
    pbl_test_assert(pbl_override_difftime(INT64_MAX, INT64_MIN) > 1.8e19);
    pbl_test_assert(pbl_override_difftime(INT64_MIN, 0) == -9223372036854775808.0);
  }
  pbl_test_assert(pbl_override_difftime(2147483647, 0) == 2147483647);
}

// 2026-06-22 12:00:00 local summer time in Brussels (UTC+1, DST +1h), i.e. 10:00 UTC.
static const time_t s_brussels_summer_utc = 1782122400;

static struct pbl_tm prv_brussels_summer_noon(int32_t gmtoff) {
  return (struct pbl_tm){
    .tm_year = 126,
    .tm_mon = 5,
    .tm_mday = 22,
    .tm_hour = 12,
    .tm_isdst = 1,
    .tm_gmtoff = gmtoff,
  };
}

PBL_TEST(pbl_std, mktime_tm_gmtoff_includes_dst) {
  s_gmtoffset = 3600;
  s_dstoffset = 3600;
  struct pbl_tm tm = prv_brussels_summer_noon(7200);
  pbl_test_assert_eq(pbl_override_mktime(&tm), s_brussels_summer_utc);
}

PBL_TEST(pbl_std, mktime_legacy_tm_gmtoff_excludes_dst) {
  // Apps built with SDK rev 89 or older hold the standard time offset in tm_gmtoff.
  s_gmtoffset = 3600;
  s_dstoffset = 3600;
  s_expects_legacy_tm_gmtoff = true;
  struct pbl_tm tm = prv_brussels_summer_noon(3600);
  pbl_test_assert_eq(pbl_override_mktime(&tm), s_brussels_summer_utc);
}

// 2026-10-01T16:00:00Z and 2040-06-01T12:00:00Z
static const time_t s_2026 = 1790870400;
static const time_t s_2040 = 2222164800LL;

PBL_TEST(pbl_std, time_is_64_bit) {
  fake_rtc_init(0, s_2040);
  time_t t = 0;
  pbl_test_assert(pbl_override_time(&t) == s_2040);
  pbl_test_assert(t == s_2040);
  pbl_test_assert(pbl_override_time(nullptr) == s_2040);
}

PBL_TEST(pbl_std, time32_writes_only_32_bits) {
  fake_rtc_init(0, s_2040);
  struct {
    pbl_time32_t t;
    uint32_t guard;
  } out = {.guard = 0xdeadbeef};
  const pbl_time32_t t = pbl_override_time_time32(&out.t);
  pbl_test_assert_eq(t, (int32_t)(uint32_t)s_2040);
  pbl_test_assert_eq(out.t, t);
  pbl_test_assert_eq(out.guard, 0xdeadbeef);
  // Widening it again gives the real time back.
  pbl_test_assert(app_time_from_time32(t) == s_2040);
}

PBL_TEST(pbl_std, difftime_64) {
  pbl_test_assert(pbl_override_difftime(s_2040, 0) == 2222164800.0);
  pbl_test_assert(pbl_override_difftime(0, s_2040) == -2222164800.0);
  pbl_test_assert(pbl_override_difftime(10, 30) == -20.0);
  pbl_test_assert(pbl_override_difftime(1LL << 40, 0) == 1099511627776.0);
  pbl_test_assert(pbl_override_difftime(3, 0) == 3.0);
  pbl_test_assert(pbl_override_difftime(5, 5) == 0.0);
}

PBL_TEST(pbl_std, difftime_32_wraps_like_apps) {
  pbl_test_assert(pbl_override_difftime_time32(30, 10) == 20.0);
  pbl_test_assert(pbl_override_difftime_time32(10, 30) == -20.0);
  // Across the 2038 wrap, an app's 32-bit subtraction still gives a small difference.
  pbl_test_assert(pbl_override_difftime_time32(INT32_MIN, INT32_MAX) == 1.0);
}

static struct pbl_tm prv_tm(int year, int mon, int mday, int hour) {
  return (struct pbl_tm){
    .tm_year = year - PBL_TM_YEAR_ORIGIN,
    .tm_mon = mon,
    .tm_mday = mday,
    .tm_hour = hour,
  };
}

PBL_TEST(pbl_std, mktime_64_past_2038) {
  fake_rtc_init(0, s_2026);
  struct pbl_tm tm = prv_tm(2040, 5, 1, 12);
  pbl_test_assert(pbl_override_mktime(&tm) == s_2040);
}

PBL_TEST(pbl_std, mktime_32) {
  // In 2026, a 2040 time can't be told apart from 1904 by a 32-bit app.
  fake_rtc_init(0, s_2026);
  struct pbl_tm tm = prv_tm(2040, 5, 1, 12);
  pbl_test_assert_eq(pbl_override_mktime_time32(&tm), -1);
  tm = prv_tm(2030, 0, 1, 0);
  pbl_test_assert_eq(pbl_override_mktime_time32(&tm), 1893456000);

  // In 2040 it comes back wrapped, and widens to the right time.
  fake_rtc_init(0, s_2040);
  tm = prv_tm(2040, 5, 1, 12);
  const pbl_time32_t t = pbl_override_mktime_time32(&tm);
  pbl_test_assert_eq(t, (int32_t)(uint32_t)s_2040);
  pbl_test_assert(app_time_from_time32(t) == s_2040);
}
