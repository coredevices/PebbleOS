/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>

#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <services/clock/tz_storage.h>

static const TimezoneInfo s_tz = {
  .tm_zone = {'C', 'E', '*', 'T', 0},
  .dst_id = 7,
  .timezone_id = -321,
  .tm_gmtoff = 3600,
  .dst_start = 1711846800,
  .dst_end = 1729990800,
};

PBL_TEST_SETUP(tz_storage_flash) {
  fake_spi_flash_init(0, 0x2000000);
  fake_rtc_init(0, 1700000000);
}

PBL_TEST_TEARDOWN(tz_storage_flash) {
  fake_spi_flash_cleanup();
}

PBL_TEST(tz_storage_flash, erased) {
  pbl_test_assert(!tz_storage_is_set());

  TimezoneInfo tz;
  memset(&tz, 0xaa, sizeof(tz));
  tz_storage_load(&tz);
  const TimezoneInfo zero = {0};
  pbl_test_assert_mem_eq(&tz, &zero, sizeof(tz));
}

PBL_TEST(tz_storage_flash, save_load) {
  tz_storage_save(&s_tz);
  pbl_test_assert(tz_storage_is_set());
  fake_flash_assert_untouched_outside(PART_TZINFO_OFFSET, PART_TZINFO_OFFSET + PART_TZINFO_SIZE);

  TimezoneInfo tz = {0};
  tz_storage_load(&tz);
  pbl_test_assert_mem_eq(tz.tm_zone, s_tz.tm_zone, sizeof(tz.tm_zone));
  pbl_test_assert_eq(tz.dst_id, s_tz.dst_id);
  pbl_test_assert_eq(tz.timezone_id, s_tz.timezone_id);
  pbl_test_assert_eq(tz.tm_gmtoff, s_tz.tm_gmtoff);
  pbl_test_assert_eq(tz.dst_start, s_tz.dst_start);
  pbl_test_assert_eq(tz.dst_end, s_tz.dst_end);

  // A second save replaces the first on NOR flash
  TimezoneInfo other = s_tz;
  other.tm_gmtoff = -7200;
  other.timezone_id = 12;
  tz_storage_save(&other);
  tz_storage_load(&tz);
  pbl_test_assert_eq(tz.tm_gmtoff, -7200);
  pbl_test_assert_eq(tz.timezone_id, 12);
}

PBL_TEST(tz_storage_flash, dst_past_2106) {
  // Mar and Oct 2107, stored as their low 32 bits
  TimezoneInfo later = s_tz;
  later.dst_start = 4330717200;
  later.dst_end = 4348861200;
  tz_storage_save(&later);

  fake_rtc_init(0, 4340000000);
  TimezoneInfo tz = {0};
  tz_storage_load(&tz);
  pbl_test_assert_eq(tz.dst_start, later.dst_start);
  pbl_test_assert_eq(tz.dst_end, later.dst_end);

  // No DST stays 0
  later.dst_start = 0;
  later.dst_end = 0;
  tz_storage_save(&later);
  tz_storage_load(&tz);
  pbl_test_assert_eq(tz.dst_start, 0);
  pbl_test_assert_eq(tz.dst_end, 0);
}

PBL_TEST(tz_storage_flash, clear) {
  tz_storage_save(&s_tz);
  tz_storage_clear();
  pbl_test_assert(!tz_storage_is_set());
  pbl_test_assert(pbl_flash_is_erased(FLASH, PART_TZINFO_OFFSET, PART_TZINFO_SIZE));
}

PBL_TEST(tz_storage_flash, unknown_version) {
  const uint8_t version = 2;
  pbl_flash_write(FLASH, PART_TZINFO_OFFSET, &version, 1);
  pbl_test_assert(!tz_storage_is_set());

  TimezoneInfo tz = s_tz;
  tz_storage_load(&tz);
  pbl_test_assert_eq(tz.tm_gmtoff, 0);
  pbl_test_assert_eq(tz.timezone_id, 0);
}
