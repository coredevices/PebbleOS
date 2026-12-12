/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/fs/fs.h>

#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <pbl_test.h>
#include <pebble/core/events.h>
#include <pebble/resource/language_pack.h>
#include <pebble/services/language_pack.h>
#include <pebble/services/put_bytes/put_bytes_storage_file.h>
#include <pebble/shell/prefs.h>
#include <resource/resource_ids.auto.h>
#include <stubs_logging.h>
#include <stubs_pbl_malloc.h>
#include <stubs_process_regions.h>

void launcher_task_add_callback(void (*callback)(void *data), void *data) {
  callback(data);
}

void event_put(PebbleEvent *event) {
}

static ShellLanguage s_language;

ShellLanguage shell_prefs_get_language(void) {
  return s_language;
}

bool shell_prefs_get_language_english(void) {
  return s_language == ShellLanguageEnglish;
}

void shell_prefs_set_language(ShellLanguage language) {
  s_language = language;
}

PBL_TEST_SETUP(language_pack_storage) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  pbl_fs_format("/");
  s_language = ShellLanguageInstalledPack;
  language_pack_set_resource(RESOURCE_ID_STRINGS);
}

static bool prv_add_pack(uint8_t value, bool success) {
  uint8_t buffer[sizeof(PutBytesStorageInfo) + sizeof(LANGUAGE_PACK_ADD_FILENAME)];
  PutBytesStorageInfo *info = (PutBytesStorageInfo *)buffer;
  strcpy(info->filename, LANGUAGE_PACK_ADD_FILENAME);
  PutBytesStorage storage = {};
  const bool initialized = pb_storage_file_init(&storage, ObjectFile, 1, info, 0);
  if (initialized) {
    pb_storage_file_write(&storage, 0, &value, 1);
    storage.current_offset = 1;
  }
  pb_storage_file_deinit(&storage, initialized && success);
  return initialized;
}

static void prv_assert_pack(uint8_t slot, uint8_t value) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, language_pack_filename(slot), PBL_FS_O_READ), 0);
  uint8_t data;
  pbl_test_assert_eq(pbl_fs_read(&file, &data, 1), 1);
  pbl_test_assert_eq(data, value);
  pbl_fs_close(&file);
}

PBL_TEST(language_pack_storage, fills_slots_without_replacing_existing_packs) {
  for (uint8_t slot = 0; slot < LANGUAGE_PACK_COUNT; ++slot) {
    pbl_test_assert(prv_add_pack(slot, true));
  }
  pbl_test_assert(!prv_add_pack(99, true));
  for (uint8_t slot = 0; slot < LANGUAGE_PACK_COUNT; ++slot) {
    prv_assert_pack(slot, slot);
  }
}

PBL_TEST(language_pack_storage, reuses_removed_slot) {
  pbl_test_assert(prv_add_pack(0, true));
  pbl_test_assert(prv_add_pack(1, true));
  pbl_test_assert(prv_add_pack(2, true));
  pbl_test_assert_eq(pbl_fs_unlink("/lang1"), 0);
  pbl_test_assert(prv_add_pack(3, true));
  prv_assert_pack(0, 0);
  prv_assert_pack(1, 3);
  prv_assert_pack(2, 2);
}

PBL_TEST(language_pack_storage, failed_transfer_preserves_existing_pack) {
  pbl_test_assert(prv_add_pack(0, true));
  pbl_test_assert(prv_add_pack(1, false));
  prv_assert_pack(0, 0);
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, "/lang1", PBL_FS_O_READ), -ENOENT);
}

PBL_TEST(language_pack_storage, first_add_keeps_builtin_english_active) {
  pbl_test_assert(prv_add_pack(0, true));
  pbl_test_assert_eq(s_language, ShellLanguageEnglish);
}

PBL_TEST(language_pack_storage, extra_add_preserves_selected_pack) {
  pbl_test_assert(prv_add_pack(0, true));
  s_language = ShellLanguageInstalledPack;
  pbl_test_assert(prv_add_pack(1, true));
  pbl_test_assert_eq(s_language, ShellLanguageInstalledPack);
}

static bool prv_legacy_transfer(uint8_t value, bool success) {
  uint8_t buffer[sizeof(PutBytesStorageInfo) + sizeof("/lang")];
  PutBytesStorageInfo *info = (PutBytesStorageInfo *)buffer;
  strcpy(info->filename, "/lang");
  PutBytesStorage storage = {};
  if (!pb_storage_file_init(&storage, ObjectFile, 1, info, 0)) {
    return false;
  }
  // Old phone apps expect the language to switch on completion, not before.
  pbl_test_assert_eq(s_language, ShellLanguagePack2);
  pb_storage_file_write(&storage, 0, &value, 1);
  storage.current_offset = 1;
  pb_storage_file_deinit(&storage, success);
  return true;
}

PBL_TEST(language_pack_storage, legacy_transfer_selects_slot_zero) {
  s_language = ShellLanguagePack2;
  pbl_test_assert(prv_legacy_transfer(5, true));
  pbl_test_assert_eq(s_language, ShellLanguageInstalledPack);
  prv_assert_pack(0, 5);
}

PBL_TEST(language_pack_storage, legacy_transfer_replaces_slot_zero) {
  pbl_test_assert(prv_add_pack(0, true));
  pbl_test_assert(prv_add_pack(1, true));
  s_language = ShellLanguagePack2;
  pbl_test_assert(prv_legacy_transfer(7, true));
  prv_assert_pack(0, 7);
  prv_assert_pack(1, 1);
}

PBL_TEST(language_pack_storage, failed_legacy_transfer_keeps_language) {
  s_language = ShellLanguagePack2;
  pbl_test_assert(prv_legacy_transfer(5, false));
  pbl_test_assert_eq(s_language, ShellLanguagePack2);
}

PBL_TEST(language_pack_storage, other_files_are_untouched) {
  uint8_t buffer[sizeof(PutBytesStorageInfo) + sizeof("/other")];
  PutBytesStorageInfo *info = (PutBytesStorageInfo *)buffer;
  strcpy(info->filename, "/other");
  PutBytesStorage storage = {};
  pbl_test_assert(pb_storage_file_init(&storage, ObjectFile, 1, info, 0));
  pbl_test_assert_str_eq(info->filename, "/other");
  pb_storage_file_deinit(&storage, true);
  pbl_test_assert_eq(s_language, ShellLanguageInstalledPack);
}

PBL_TEST(language_pack_storage, transfer_blocks_removing_its_slot) {
  pbl_test_assert(prv_add_pack(0, true));
  uint8_t buffer[sizeof(PutBytesStorageInfo) + sizeof(LANGUAGE_PACK_ADD_FILENAME)];
  PutBytesStorageInfo *info = (PutBytesStorageInfo *)buffer;
  strcpy(info->filename, LANGUAGE_PACK_ADD_FILENAME);
  PutBytesStorage storage = {};
  pbl_test_assert(pb_storage_file_init(&storage, ObjectFile, 1, info, 0));
  pbl_test_assert_str_eq(info->filename, "/lang1");
  pbl_test_assert(!language_pack_remove(1));
  pbl_test_assert(language_pack_remove(0));
  pb_storage_file_deinit(&storage, true);
  pbl_test_assert(language_pack_remove(1));
}
