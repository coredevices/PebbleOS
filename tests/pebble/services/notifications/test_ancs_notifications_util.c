/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <clar.h>
#include <pebble/services/notifications/ancs/ancs_notifications_util.h>

// Stubs
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <pbl/util/units.h>

#include <fakes/fake_rtc.h>
#include <pebble/services/time.h>

// Tests
////////////////////////////////////////////////////////////////
void test_ancs_notifications_util__initialize(void) {
}

void test_ancs_notifications_util__cleanup(void) {
}

static struct pbl_bt_ancs_attr *prv_create_ancs_attr(const char *str) {
  const size_t len = strlen(str);
  struct pbl_bt_ancs_attr *attr = malloc(sizeof(struct pbl_bt_ancs_attr) + len);
  attr->len = len;
  memcpy(&attr->value, str, len);
  return attr;
}

static void prv_destroy_ancs_attr(struct pbl_bt_ancs_attr *attr) {
  free(attr);
}

void test_ancs_notifications_util__parse_timestamp(void) {
  struct pbl_tm apr_3_13_00 = {
    .tm_sec = 0,
    .tm_min = 0,
    .tm_hour = 13,
    .tm_mday = 3,
    .tm_mon = 3, // Apr
    .tm_year = 2015 - 1900,
    .tm_isdst = 1,
    .tm_gmtoff = PBL_SEC_PER_HOUR, // DST offset (base 0 + 1h DST)
  };

  // DST info for US/Canada 2015
  TimezoneInfo tz_info = {
    .dst_start = 1425780000, // Sun, 08 Mar 2015 02:00
    .dst_end = 1446343200    // Sun, 01 Nov 2015 02:00
  };
  time_util_update_timezone(&tz_info, 0, 0);

  time_t actual = pbl_mktime(&apr_3_13_00);
  pbl_realtime_set(actual);

  struct pbl_bt_ancs_attr *valid_date = prv_create_ancs_attr("20150403T130000");
  time_t calculated = ancs_notifications_util_parse_timestamp(valid_date);
  prv_destroy_ancs_attr(valid_date);
  cl_assert_equal_i(calculated, actual);

  struct pbl_bt_ancs_attr *invalid_date = prv_create_ancs_attr("b4150403T123456");
  calculated = ancs_notifications_util_parse_timestamp(invalid_date);
  prv_destroy_ancs_attr(invalid_date);
  cl_assert_equal_i(calculated, 0);

  struct pbl_bt_ancs_attr *crazy_bad_date = prv_create_ancs_attr("F");
  calculated = ancs_notifications_util_parse_timestamp(crazy_bad_date);
  prv_destroy_ancs_attr(crazy_bad_date);
  cl_assert_equal_i(calculated, 0);

  struct pbl_bt_ancs_attr *zero_length_date = prv_create_ancs_attr("");
  calculated = ancs_notifications_util_parse_timestamp(zero_length_date);
  prv_destroy_ancs_attr(zero_length_date);
  cl_assert_equal_i(calculated, 0);
}
