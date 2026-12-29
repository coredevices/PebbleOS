/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/settings/settings.h>
#include <pbl/util/size.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/put_bytes/put_bytes.h>

// Fixture
////////////////////////////////////////////////////////////////

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_pfs.h>
#include <fake_spi_flash.h>

// Stubs
////////////////////////////////////////////////////////////////

void app_install_clear_app_db(void) {
}

void put_bytes_cancel(void) {
}

typedef void (*InstallCallbackDoneCallback)(void *);
bool app_install_do_callbacks(InstallEventType event_type, AppInstallId install_id, Uuid *uuid,
                              InstallCallbackDoneCallback done_callback, void *done_callback_data) {
  return true;
}

bool app_fetch_in_progress(void) {
  return false;
}

void app_fetch_cancel_from_sys_work(void) {
}

// The one app built into this test's firmware
static const Uuid s_builtin_uuid = {0x07, 0xe0, 0xd9, 0xcb, 0x89, 0x57, 0x4b, 0xf7,
                                    0x9d, 0x42, 0x35, 0xbf, 0x47, 0xca, 0xad, 0xfe};

AppInstallId app_get_install_id_for_uuid_from_registry(const Uuid *uuid) {
  return uuid_equal(uuid, &s_builtin_uuid) ? -2 : INSTALL_ID_INVALID;
}

extern AppInstallId app_db_check_next_unique_id(void);

static const AppDBEntry app1 = {
  .name = "Application 1",
  .uuid =
      {0x6b, 0xf6, 0x21, 0x5b, 0xc9, 0x7f, 0x40, 0x9e, 0x8c, 0x31, 0x4f, 0x55, 0x65, 0x72, 0x22,
       0xb4},
  .app_version =
      {
        .major = 1,
        .minor = 1,
      },
  .sdk_version =
      {
        .major = 1,
        .minor = 1,
      },
  .info_flags = 0,
  .icon_resource_id = 0,
};

static const AppDBEntry app2 = {
  .name = "Application 2",
  .uuid =
      {0x55, 0xcb, 0x7c, 0x75, 0x8a, 0x35, 0x44, 0x87, 0x90, 0xa4, 0x91, 0x3f, 0x1f, 0xa6, 0x76,
       0x01},
  .app_version =
      {
        .major = 1,
        .minor = 1,
      },
  .sdk_version =
      {
        .major = 1,
        .minor = 1,
      },
  .info_flags = 0,
  .icon_resource_id = 0,
};

static const AppDBEntry app3 = {
  .name = "Application 3",
  .uuid =
      {0x7c, 0x65, 0x2e, 0xb9, 0x26, 0xd6, 0x44, 0x2c, 0x98, 0x68, 0xa4, 0x36, 0x79, 0x7d, 0xe2,
       0x05},
  .app_version =
      {
        .major = 1,
        .minor = 1,
      },
  .sdk_version =
      {
        .major = 1,
        .minor = 1,
      },
  .info_flags = 0,
  .icon_resource_id = 0,
};

// Setup
////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(app_db) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  app_db_init();

  // add all three
  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app1.uuid, sizeof(Uuid), (uint8_t *)&app1, sizeof(AppDBEntry)));

  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app2.uuid, sizeof(Uuid), (uint8_t *)&app2, sizeof(AppDBEntry)));

  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app3.uuid, sizeof(Uuid), (uint8_t *)&app3, sizeof(AppDBEntry)));
}

PBL_TEST_TEARDOWN(app_db) {
  // nada
}

// Tests
////////////////////////////////////////////////////////////////

PBL_TEST(app_db, basic_test) {
  // confirm all three are there
  pbl_test_assert(app_db_get_len((uint8_t *)&app1.uuid, sizeof(Uuid)) > 0);
  pbl_test_assert(app_db_get_len((uint8_t *)&app2.uuid, sizeof(Uuid)) > 0);
  pbl_test_assert(app_db_get_len((uint8_t *)&app3.uuid, sizeof(Uuid)) > 0);

  // remove #1 and confirm it's deleted
  pbl_test_assert_eq(0, app_db_delete((uint8_t *)&app1.uuid, sizeof(Uuid)));
  pbl_test_assert_eq(0, app_db_get_len((uint8_t *)&app1.uuid, sizeof(Uuid)));

  // add 1 back so it's clean
  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app1.uuid, sizeof(Uuid), (uint8_t *)&app1, sizeof(AppDBEntry)));

  AppDBEntry temp;
  pbl_test_assert_eq(
      0, app_db_read((uint8_t *)&app1.uuid, sizeof(Uuid), (uint8_t *)&temp, sizeof(AppDBEntry)));

  pbl_test_assert_eq(5, app_db_check_next_unique_id());

  // check app 1
  memset(&temp, 0, sizeof(AppDBEntry));
  pbl_test_assert_eq(0, app_db_get_app_entry_for_uuid(&app1.uuid, &temp));
  pbl_test_assert(uuid_equal(&app1.uuid, &temp.uuid));
  pbl_test_assert_eq(0, strncmp((char *)&app1.name, (char *)&temp.name, APP_NAME_SIZE_BYTES));

  // check app 2
  memset(&temp, 0, sizeof(AppDBEntry));
  pbl_test_assert_eq(0, app_db_get_app_entry_for_uuid(&app1.uuid, &temp));
  pbl_test_assert(uuid_equal(&app1.uuid, &temp.uuid));
  pbl_test_assert_eq(0, strncmp((char *)&app1.name, (char *)&temp.name, APP_NAME_SIZE_BYTES));

  // check app 3
  memset(&temp, 0, sizeof(AppDBEntry));
  pbl_test_assert_eq(0, app_db_get_app_entry_for_uuid(&app3.uuid, &temp));
  pbl_test_assert(uuid_equal(&app3.uuid, &temp.uuid));
  pbl_test_assert_eq(0, strncmp((char *)&app3.name, (char *)&temp.name, APP_NAME_SIZE_BYTES));
}

PBL_TEST(app_db, retrieve_app_db_entries_by_install_id) {
  AppDBEntry temp;

  // check app_db_get_install_id_for_uuid for app 1
  memset(&temp, 0, sizeof(AppDBEntry));
  AppInstallId app_one_id = app_db_get_install_id_for_uuid(&app1.uuid);
  pbl_test_assert(app_one_id > 0);
  pbl_test_assert_eq(0, app_db_get_app_entry_for_install_id(app_one_id, &temp));
  pbl_test_assert(uuid_equal(&app1.uuid, &temp.uuid));

  // check app_db_get_install_id_for_uuid for app 2
  memset(&temp, 0, sizeof(AppDBEntry));
  AppInstallId app_two_id = app_db_get_install_id_for_uuid(&app2.uuid);
  pbl_test_assert(app_one_id > 0);
  pbl_test_assert_eq(0, app_db_get_app_entry_for_install_id(app_two_id, &temp));
  pbl_test_assert(uuid_equal(&app2.uuid, &temp.uuid));

  // check app_db_get_install_id_for_uuid for app 3
  memset(&temp, 0, sizeof(AppDBEntry));
  AppInstallId app_three_id = app_db_get_install_id_for_uuid(&app3.uuid);
  pbl_test_assert(app_one_id > 0);
  pbl_test_assert_eq(0, app_db_get_app_entry_for_install_id(app_three_id, &temp));
  pbl_test_assert(uuid_equal(&app3.uuid, &temp.uuid));
}

PBL_TEST(app_db, retrieve_app_db_entries_by_uuid) {
  AppDBEntry temp;

  // check app_db_get_install_id_for_uuid for app 1
  memset(&temp, 0, sizeof(AppDBEntry));
  pbl_test_assert_eq(0, app_db_get_app_entry_for_uuid(&app1.uuid, &temp));
  pbl_test_assert(uuid_equal(&app1.uuid, &temp.uuid));

  // check app_db_get_install_id_for_uuid for app 2
  memset(&temp, 0, sizeof(AppDBEntry));
  pbl_test_assert_eq(0, app_db_get_app_entry_for_uuid(&app2.uuid, &temp));
  pbl_test_assert(uuid_equal(&app2.uuid, &temp.uuid));

  // check app_db_get_install_id_for_uuid for app 3
  memset(&temp, 0, sizeof(AppDBEntry));
  pbl_test_assert_eq(0, app_db_get_app_entry_for_uuid(&app3.uuid, &temp));
  pbl_test_assert(uuid_equal(&app3.uuid, &temp.uuid));
}

PBL_TEST(app_db, overwrite) {
  // add 3 of the same. Confirm that the entry was overwritten by checking next ID.
  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app1.uuid, sizeof(Uuid), (uint8_t *)&app1, sizeof(AppDBEntry)));
  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app1.uuid, sizeof(Uuid), (uint8_t *)&app1, sizeof(AppDBEntry)));
  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app1.uuid, sizeof(Uuid), (uint8_t *)&app1, sizeof(AppDBEntry)));
  pbl_test_assert(app_db_check_next_unique_id() == 4);

  // add two more duplicates of a different app. Confirm it only increments by 1.
  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app2.uuid, sizeof(Uuid), (uint8_t *)&app2, sizeof(AppDBEntry)));
  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app2.uuid, sizeof(Uuid), (uint8_t *)&app2, sizeof(AppDBEntry)));
  pbl_test_assert(app_db_check_next_unique_id() == 4);
}

PBL_TEST(app_db, test_exists) {
  pbl_test_assert(!app_db_exists_install_id(-1));
  pbl_test_assert(!app_db_exists_install_id(0));
  pbl_test_assert(app_db_exists_install_id(1));
  pbl_test_assert(app_db_exists_install_id(2));
  pbl_test_assert(app_db_exists_install_id(3));
  pbl_test_assert(!app_db_exists_install_id(4));
}

static const uint8_t some_data[] = {0x01, 0x02, 0x17, 0x54};

void prv_enumerate_entries(AppInstallId install_id, AppDBEntry *entry, void *data) {
  switch (install_id) {
    case 1:
      pbl_test_assert_mem_eq(&app1, entry, sizeof(AppDBEntry));
      break;
    case 2:
      pbl_test_assert_mem_eq(&app2, entry, sizeof(AppDBEntry));
      break;
    case 3:
      pbl_test_assert_mem_eq(&app3, entry, sizeof(AppDBEntry));
      break;
    default:
      break;
  }
  pbl_test_assert_mem_eq((uint8_t *)some_data, (uint8_t *)data, sizeof(some_data));
}

PBL_TEST(app_db, enumerate) {
  app_db_enumerate_entries(prv_enumerate_entries, (void *)&some_data);
}

static void prv_assert_legacy_grant_denied(AppInstallId id, AppDBEntry *entry, void *unused) {
  pbl_test_assert_eq(0, entry->permissions);
}

PBL_TEST(app_db, reads_legacy_stored_records_without_grant) {
  const AppInstallId id = app_db_get_install_id_for_uuid(&app1.uuid);
  struct pbl_settings_file file;
  pbl_test_assert_eq(0, pbl_settings_open(&file, "/appdb", 20 * 1024));
  pbl_test_assert_eq(0, pbl_settings_set(&file, &id, sizeof(id), &app1, APP_DB_LEGACY_ENTRY_SIZE));
  pbl_settings_close(&file);
  AppDBEntry entry;
  memset(&entry, 0xff, sizeof(entry));
  pbl_test_assert_eq(0, app_db_get_app_entry_for_uuid(&app1.uuid, &entry));
  pbl_test_assert_eq(0, entry.permissions);
  pbl_test_assert_mem_eq(&app1, &entry, APP_DB_LEGACY_ENTRY_SIZE);
  pbl_test_assert_eq(0, app_db_get_app_entry_for_install_id(id, &entry));
  pbl_test_assert_eq(0, entry.permissions);
  app_db_enumerate_entries(prv_assert_legacy_grant_denied, NULL);
}

PBL_TEST(app_db, reserved_uuids_rejected) {
  const Uuid reserved[] = {UUID_SYSTEM, UUID_INVALID_INIT, s_builtin_uuid};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(reserved); i++) {
    AppDBEntry entry = app1;
    entry.uuid = reserved[i];
    for (int len = APP_DB_LEGACY_ENTRY_SIZE; len <= (int)sizeof(AppDBEntry);
         len += sizeof(entry.permissions)) {
      pbl_test_assert_eq(
          app_db_insert((uint8_t *)&entry.uuid, sizeof(Uuid), (uint8_t *)&entry, len), -EINVAL);
    }
    pbl_test_assert_eq(app_db_get_install_id_for_uuid(&reserved[i]), INSTALL_ID_INVALID);
  }
  // Nothing was stored, so the first real app still gets the first id
  pbl_test_assert_eq(
      0, app_db_insert((uint8_t *)&app1.uuid, sizeof(Uuid), (uint8_t *)&app1, sizeof(AppDBEntry)));
  pbl_test_assert_eq(app_db_get_install_id_for_uuid(&app1.uuid), 1);
}
