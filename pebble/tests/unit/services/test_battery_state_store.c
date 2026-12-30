/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/board/partitions.h>
#include <pbl/drivers/flash.h>

#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <services/battery/battery_state_store.h>

#ifdef CONFIG_SETTINGS
#include <fake_pfs.h>
#include <fs/pfs/pfs.h>
#endif

struct state {
  uint32_t a;
  uint8_t b[20];
};

static const struct state s_state = {
  .a = 0x12345678,
  .b = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20},
};

PBL_TEST_SETUP(battery_state_store) {
  fake_spi_flash_init(0, 0x2000000);
#ifdef CONFIG_SETTINGS
  fake_pfs_mount();
#endif
}

PBL_TEST_TEARDOWN(battery_state_store) {
  fake_spi_flash_cleanup();
}

PBL_TEST(battery_state_store, load_nothing_saved) {
  struct state out;
  pbl_test_assert_eq(battery_state_store_load(&out, sizeof(out)), -ENOENT);
}

PBL_TEST(battery_state_store, save_load_erase) {
  pbl_test_assert_eq(battery_state_store_save(&s_state, sizeof(s_state)), 0);

  struct state out = {0};
  pbl_test_assert_eq(battery_state_store_load(&out, sizeof(out)), 0);
  pbl_test_assert_mem_eq(&out, &s_state, sizeof(out));

  // Saving again replaces the state
  struct state other = s_state;
  other.a = 0x0f0f0f0f;
  pbl_test_assert_eq(battery_state_store_save(&other, sizeof(other)), 0);
  pbl_test_assert_eq(battery_state_store_load(&out, sizeof(out)), 0);
  pbl_test_assert_mem_eq(&out, &other, sizeof(out));

  pbl_test_assert_eq(battery_state_store_erase(), 0);
  pbl_test_assert_eq(battery_state_store_load(&out, sizeof(out)), -ENOENT);
}

#ifndef CONFIG_SETTINGS
PBL_TEST(battery_state_store, flash_region) {
  pbl_test_assert_eq(battery_state_store_save(&s_state, sizeof(s_state)), 0);

  struct state raw;
  pbl_flash_read(FLASH, PART_MFG_BATTERY_STATE_OFFSET, &raw, sizeof(raw));
  pbl_test_assert_mem_eq(&raw, &s_state, sizeof(raw));
  fake_flash_assert_untouched_outside(PART_MFG_BATTERY_STATE_OFFSET,
                                      PART_MFG_BATTERY_STATE_OFFSET + PART_MFG_BATTERY_STATE_SIZE);

  pbl_test_assert_eq(battery_state_store_erase(), 0);
  pbl_test_assert(
      pbl_flash_is_erased(FLASH, PART_MFG_BATTERY_STATE_OFFSET, PART_MFG_BATTERY_STATE_SIZE));
}

PBL_TEST(battery_state_store, too_large) {
  static uint8_t big[PART_MFG_BATTERY_STATE_SIZE + 1];
  pbl_test_assert_eq(battery_state_store_save(big, sizeof(big)), -EINVAL);
  pbl_test_assert_eq(battery_state_store_load(big, sizeof(big)), -EINVAL);
  pbl_test_assert_eq(fake_flash_write_count(), 0);
}

PBL_TEST(battery_state_store, load_shorter) {
  // The region keeps no size: a prefix of the state loads
  pbl_test_assert_eq(battery_state_store_save(&s_state, sizeof(s_state)), 0);
  uint32_t a = 0;
  pbl_test_assert_eq(battery_state_store_load(&a, sizeof(a)), 0);
  pbl_test_assert_eq(a, s_state.a);
}
#else
PBL_TEST(battery_state_store, load_other_size) {
  pbl_test_assert_eq(battery_state_store_save(&s_state, sizeof(s_state)), 0);
  uint32_t a = 0;
  pbl_test_assert_eq(battery_state_store_load(&a, sizeof(a)), -ENOENT);
  pbl_test_assert_eq(a, 0);
}

PBL_TEST(battery_state_store, too_large) {
  static uint8_t big[4096];
  pbl_test_assert_lt(battery_state_store_save(big, sizeof(big)), 0);
}

PBL_TEST(battery_state_store, erase_nothing_saved) {
  pbl_test_assert_eq(battery_state_store_erase(), 0);
}

static void prv_fill_fs(void) {
  char name[16];
  int n = 0;
  for (size_t size = pfs_get_size(); size >= 256; size /= 2) {
    while (true) {
      struct pbl_fs_file file;
      snprintf(name, sizeof(name), "/fill%d", n++);
      if (fake_pfs_create(&file, name, size) < 0) {
        break;
      }
      pbl_fs_close(&file);
    }
  }
}

PBL_TEST(battery_state_store, open_failure) {
  prv_fill_fs();
  struct state out;
  pbl_test_assert_lt(battery_state_store_save(&s_state, sizeof(s_state)), 0);
  pbl_test_assert_lt(battery_state_store_load(&out, sizeof(out)), 0);
  pbl_test_assert_lt(battery_state_store_erase(), 0);
}
#endif
