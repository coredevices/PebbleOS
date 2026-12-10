/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/settings/settings.h>

#include <clar.h>
#include <fake_pbl_malloc.h>
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <pebble/services/blob_db/faithful.h>
#include <pebble/services/bluetooth/bt_settings.h>

void test_bt_settings__initialize(void) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
}

void test_bt_settings__defaults(void) {
  cl_assert_equal_b(bt_settings_get_airplane_mode(), false);
  cl_assert_equal_b(bt_settings_get_handsfree(), false);
}

void test_bt_settings__persist_each_setting(void) {
  bt_settings_set_handsfree(true);
  cl_assert_equal_b(bt_settings_get_handsfree(), true);
  cl_assert_equal_b(bt_settings_get_airplane_mode(), false);

  bt_settings_set_airplane_mode(true);
  bt_settings_set_handsfree(false);
  cl_assert_equal_b(bt_settings_get_handsfree(), false);
  cl_assert_equal_b(bt_settings_get_airplane_mode(), true);
}

void test_bt_settings__persist(void) {
  bt_settings_set_airplane_mode(true);
  cl_assert_equal_b(bt_settings_get_airplane_mode(), true);

  bt_settings_set_airplane_mode(false);
  cl_assert_equal_b(bt_settings_get_airplane_mode(), false);
}

static void prv_write_legacy(const char *key, size_t key_len, bool value) {
  struct pbl_settings_file file;

  cl_assert_equal_i(pbl_settings_open(&file, "/gap_bonding_db", 4096), 0);
  cl_assert_equal_i(pbl_settings_set(&file, key, key_len, &value, sizeof(value)), 0);
  pbl_settings_close(&file);
}

static void prv_assert_legacy_deleted(void) {
  struct pbl_fs_dirent entry;

  cl_assert(pbl_fs_stat("/gap_bonding_db", &entry) != 0);
}

void test_bt_settings__migrate_faithful(void) {
  prv_write_legacy("IS_UNFAITHFUL", sizeof("IS_UNFAITHFUL"), false);
  prv_write_legacy("AIRPLANE_MODE", sizeof("AIRPLANE_MODE"), true);

  cl_assert_equal_b(bt_settings_get_airplane_mode(), true);
  prv_assert_legacy_deleted();
  cl_assert_equal_b(blob_db_is_faithful(), true);
}

void test_bt_settings__migrate_unfaithful(void) {
  prv_write_legacy("IS_UNFAITHFUL", sizeof("IS_UNFAITHFUL"), true);

  cl_assert_equal_b(bt_settings_get_airplane_mode(), false);
  prv_assert_legacy_deleted();
  cl_assert_equal_b(blob_db_is_faithful(), false);
}

void test_bt_settings__migrate_faithful_first(void) {
  prv_write_legacy("IS_UNFAITHFUL", sizeof("IS_UNFAITHFUL"), false);
  prv_write_legacy("AIRPLANE_MODE", sizeof("AIRPLANE_MODE"), true);

  cl_assert_equal_b(blob_db_is_faithful(), true);
  cl_assert_equal_b(bt_settings_get_airplane_mode(), true);
  prv_assert_legacy_deleted();
  cl_assert_equal_b(blob_db_is_faithful(), true);
}

void test_bt_settings__migrate_without_faithfulness(void) {
  prv_write_legacy("AIRPLANE_MODE", sizeof("AIRPLANE_MODE"), false);

  cl_assert_equal_b(bt_settings_get_airplane_mode(), false);
  prv_assert_legacy_deleted();
  cl_assert_equal_b(blob_db_is_faithful(), false);
}

void test_bt_settings__migrate_keeps_faithfulness(void) {
  blob_db_set_faithful(true);
  prv_write_legacy("IS_UNFAITHFUL", sizeof("IS_UNFAITHFUL"), true);

  cl_assert_equal_b(bt_settings_get_airplane_mode(), false);
  prv_assert_legacy_deleted();
  cl_assert_equal_b(blob_db_is_faithful(), true);
}

void test_bt_settings__migrate(void) {
  const bool airplane_mode = true;
  struct pbl_settings_file file;
  struct pbl_fs_dirent entry;

  cl_assert_equal_i(pbl_settings_open(&file, "/gap_bonding_db", 4096), 0);
  cl_assert_equal_i(pbl_settings_set(&file, "AIRPLANE_MODE", sizeof("AIRPLANE_MODE"),
                                     &airplane_mode, sizeof(airplane_mode)),
                    0);
  pbl_settings_close(&file);

  cl_assert_equal_b(bt_settings_get_airplane_mode(), true);

  cl_assert(pbl_fs_stat("/gap_bonding_db", &entry) != 0);
}
