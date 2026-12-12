/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>
#include <time.h>

#include <pbl/util/time.h>

#include <pbl_test.h>

PBL_TEST(gmtime, epoch) {
  const time_t t = 0;
  struct pbl_tm tm;
  memset(&tm, 0xff, sizeof(tm));

  pbl_test_assert(pbl_gmtime_r(&t, &tm) == &tm);
  pbl_test_assert_eq(tm.tm_year, 70);
  pbl_test_assert_eq(tm.tm_mon, 0);
  pbl_test_assert_eq(tm.tm_mday, 1);
  pbl_test_assert_eq(tm.tm_hour, 0);
  pbl_test_assert_eq(tm.tm_wday, 4);
  pbl_test_assert_eq(tm.tm_isdst, 0);
  pbl_test_assert_eq(tm.tm_gmtoff, 0);
  pbl_test_assert_str_eq(tm.tm_zone, "UTC");
}

PBL_TEST(gmtime, mktime_round_trip) {
  for (time_t t = 0; t < INT32_MAX - 12345677; t += 12345677) {
    struct pbl_tm tm;
    pbl_gmtime_r(&t, &tm);
    pbl_test_assert_eq(pbl_mktime(&tm), t);
  }
}
