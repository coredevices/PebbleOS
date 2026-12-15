/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "timezone_fixture.auto.h"

#include <string.h>

#include <pbl_test.h>
#include <pebble/services/clock.h>
#include <pebble/services/time.h>
#include <pebble/services/timezone_database.h>

//! Find a region ID for the given region name.
//! @return a valid, matching region ID, or -1 if no region was found
int timezone_database_find_region_by_name(const char *region_name, int region_name_length);

#include <pebble/resource/resource.h>
size_t resource_load_byte_range_system(ResAppNum app_num, uint32_t resource_id,
                                       uint32_t start_offset, uint8_t *data, size_t num_bytes) {
  memcpy(data, ((uint8_t *)s_timezone_database) + start_offset, num_bytes);
  return num_bytes;
}

#define FIND_REGION(name) timezone_database_find_region_by_name(name, strlen(name));

PBL_TEST(timezone_database, get_region_count) {
  // Note this test will break every time we update the timezone database and that's ok. Just
  // make sure the new number is sane and update the expected number. The count is derived from
  // the number of Zone entries in pebble/apps/normal/resources/base/tzdata/timezones_olson.txt
  // after the generator's filtering (build_zoneinfo_list).
  pbl_test_assert_eq(timezone_database_get_region_count(), 309);
}

PBL_TEST(timezone_database, find_region_by_name_simple) {
  // Unfortunately we don't really care what the resulting region ids are, we should
  // just make sure the ones that exist are there and they're unique from each other.

  const int america_new_york_region = FIND_REGION("America/New_York");
  pbl_test_assert(america_new_york_region != -1);

  const int europe_minsk_region = FIND_REGION("Europe/Minsk");
  pbl_test_assert(europe_minsk_region != -1);

  // Make sure they're unique
  pbl_test_assert(america_new_york_region != europe_minsk_region);

  // Look up one that doesn't exist
  const int america_waterloo_region = FIND_REGION("America/Waterloo");
  pbl_test_assert(america_waterloo_region == -1);
}

PBL_TEST(timezone_database, find_region_by_name_links) {
  // Look up America/Los_Angeles using the US/Pacific link
  const int us_pacific_region = FIND_REGION("US/Pacific");
  pbl_test_assert(us_pacific_region != -1);

  // Look up the real America/Los_Angeles
  const int america_los_angeles_region = FIND_REGION("America/Los_Angeles");
  pbl_test_assert(america_los_angeles_region != -1);

  // Verify that they're the same underlying region
  pbl_test_assert_eq(us_pacific_region, america_los_angeles_region);

  const int america_new_york_region = FIND_REGION("America/New_York");
  pbl_test_assert(america_new_york_region != -1);
  pbl_test_assert(america_new_york_region != america_los_angeles_region);
}

PBL_TEST(timezone_database, load_region_name) {
  const char america_los_angeles_region_name[] = "America/Los_Angeles";

  const int america_los_angeles_region = FIND_REGION(america_los_angeles_region_name);
  pbl_test_assert(america_los_angeles_region != -1);

  char region_name[TIMEZONE_NAME_LENGTH];
  const bool result = timezone_database_load_region_name(america_los_angeles_region, region_name);
  pbl_test_assert(result);
  pbl_test_assert_str_eq(region_name, america_los_angeles_region_name);
}

PBL_TEST(timezone_database, load_dst_rule_los_angeles) {
  const int america_los_angeles_region = FIND_REGION("America/Los_Angeles");
  pbl_test_assert(america_los_angeles_region != -1);

  TimezoneInfo tz_info;
  bool result = timezone_database_load_region_info(america_los_angeles_region, &tz_info);
  pbl_test_assert(result);
  pbl_test_assert_str_eq("P*T", tz_info.tm_zone);
  pbl_test_assert_eq(-8 * 60 * 60, tz_info.tm_gmtoff);

  TimezoneDSTRule start;
  TimezoneDSTRule end;
  result = timezone_database_load_dst_rule(tz_info.dst_id, &start, &end);
  pbl_test_assert(result);

  pbl_test_assert_eq(start.ds_label, 'D');
  pbl_test_assert_eq(start.month, 2);
  pbl_test_assert_eq(start.mday, 8);
  pbl_test_assert_eq(start.hour, 2);

  pbl_test_assert_eq(end.ds_label, 'S');
  pbl_test_assert_eq(end.month, 10);
  pbl_test_assert_eq(end.mday, 1);
  pbl_test_assert_eq(end.hour, 2);
}

PBL_TEST(timezone_database, kazakhstan) {
  {
    const int almaty_region = FIND_REGION("Asia/Almaty");

    TimezoneInfo tz_info;
    bool result = timezone_database_load_region_info(almaty_region, &tz_info);

    pbl_test_assert(result);
    pbl_test_assert_eq(tz_info.dst_id, 0); // No DST
    // Kazakhstan unified its time zones and moved from UTC+6 to UTC+5 on
    // 2024-03-01 (tzdata 2024a); Asia/Almaty's current offset is now +5 hours.
    pbl_test_assert_eq(tz_info.tm_gmtoff, 5 * 60 * 60); // +5 hours
  }
}
