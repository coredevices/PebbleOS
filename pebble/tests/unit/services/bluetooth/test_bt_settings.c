/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/settings/settings.h>

#include <fake_pbl_malloc.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <pebble/services/blob_db/faithful.h>
#include <pebble/services/bluetooth/bt_settings.h>

PBL_TEST_SETUP(bt_settings) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
}

PBL_TEST(bt_settings, defaults) {
  pbl_test_assert(!bt_settings_get_airplane_mode());
  pbl_test_assert(!bt_settings_get_handsfree());
}

PBL_TEST(bt_settings, persist_each_setting) {
  bt_settings_set_handsfree(true);
  pbl_test_assert(bt_settings_get_handsfree());
  pbl_test_assert(!bt_settings_get_airplane_mode());

  bt_settings_set_airplane_mode(true);
  bt_settings_set_handsfree(false);
  pbl_test_assert(!bt_settings_get_handsfree());
  pbl_test_assert(bt_settings_get_airplane_mode());
}

PBL_TEST(bt_settings, persist) {
  bt_settings_set_airplane_mode(true);
  pbl_test_assert(bt_settings_get_airplane_mode());

  bt_settings_set_airplane_mode(false);
  pbl_test_assert(!bt_settings_get_airplane_mode());
}

static void prv_write_legacy(const char *key, size_t key_len, bool value) {
  struct pbl_settings_file file;

  pbl_test_assert_eq(pbl_settings_open(&file, "/gap_bonding_db", 4096), 0);
  pbl_test_assert_eq(pbl_settings_set(&file, key, key_len, &value, sizeof(value)), 0);
  pbl_settings_close(&file);
}

static void prv_assert_legacy_deleted(void) {
  struct pbl_fs_dirent entry;

  pbl_test_assert(pbl_fs_stat("/gap_bonding_db", &entry) != 0);
}

PBL_TEST(bt_settings, migrate_faithful) {
  prv_write_legacy("IS_UNFAITHFUL", sizeof("IS_UNFAITHFUL"), false);
  prv_write_legacy("AIRPLANE_MODE", sizeof("AIRPLANE_MODE"), true);

  pbl_test_assert(bt_settings_get_airplane_mode());
  prv_assert_legacy_deleted();
  pbl_test_assert(blob_db_is_faithful());
}

PBL_TEST(bt_settings, migrate_unfaithful) {
  prv_write_legacy("IS_UNFAITHFUL", sizeof("IS_UNFAITHFUL"), true);

  pbl_test_assert(!bt_settings_get_airplane_mode());
  prv_assert_legacy_deleted();
  pbl_test_assert(!blob_db_is_faithful());
}

PBL_TEST(bt_settings, migrate_faithful_first) {
  prv_write_legacy("IS_UNFAITHFUL", sizeof("IS_UNFAITHFUL"), false);
  prv_write_legacy("AIRPLANE_MODE", sizeof("AIRPLANE_MODE"), true);

  pbl_test_assert(blob_db_is_faithful());
  pbl_test_assert(bt_settings_get_airplane_mode());
  prv_assert_legacy_deleted();
  pbl_test_assert(blob_db_is_faithful());
}

PBL_TEST(bt_settings, migrate_without_faithfulness) {
  prv_write_legacy("AIRPLANE_MODE", sizeof("AIRPLANE_MODE"), false);

  pbl_test_assert(!bt_settings_get_airplane_mode());
  prv_assert_legacy_deleted();
  pbl_test_assert(!blob_db_is_faithful());
}

PBL_TEST(bt_settings, migrate_keeps_faithfulness) {
  blob_db_set_faithful(true);
  prv_write_legacy("IS_UNFAITHFUL", sizeof("IS_UNFAITHFUL"), true);

  pbl_test_assert(!bt_settings_get_airplane_mode());
  prv_assert_legacy_deleted();
  pbl_test_assert(blob_db_is_faithful());
}

PBL_TEST(bt_settings, migrate) {
  const bool airplane_mode = true;
  struct pbl_settings_file file;
  struct pbl_fs_dirent entry;

  pbl_test_assert_eq(pbl_settings_open(&file, "/gap_bonding_db", 4096), 0);
  pbl_test_assert_eq(pbl_settings_set(&file, "AIRPLANE_MODE", sizeof("AIRPLANE_MODE"),
                                      &airplane_mode, sizeof(airplane_mode)),
                     0);
  pbl_settings_close(&file);

  pbl_test_assert(bt_settings_get_airplane_mode());

  pbl_test_assert(pbl_fs_stat("/gap_bonding_db", &entry) != 0);
}
