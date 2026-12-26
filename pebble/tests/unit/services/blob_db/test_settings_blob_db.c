/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/kernel/malloc.h>
#include <pbl/kernel/thread.h>
#include <pbl/pp/protocol.h>
#include <pbl/settings/settings.h>

#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>
#include <fake_sys_work.h>
#include <fff.h>
#include <fs/pfs/pfs.h>
#include <pbl_test.h>
#include <pebble/services/blob_db/settings_blob_db.h>
#include <pebble/services/notifications/alerts_preferences_private.h>
#include <pebble/shell/prefs_private.h>

#define NOTIF_PREFS_FILE_NAME "/notifpref"
#define NOTIF_PREFS_FILE_LEN  (1024)

FAKE_VOID_FUNC(prefs_private_lock);
FAKE_VOID_FUNC(prefs_private_unlock);
FAKE_VOID_FUNC(prefs_private_handle_blob_db_event, PebbleBlobDBEvent *);
FAKE_VOID_FUNC(alerts_preferences_lock);
FAKE_VOID_FUNC(alerts_preferences_unlock);
FAKE_VOID_FUNC(alerts_preferences_handle_blob_db_event, PebbleBlobDBEvent *);
FAKE_VALUE_FUNC(int, blob_db_sync_db, BlobDBId);

// Phone changes are told apart by the thread applying them
struct pbl_thread *pbl_thread_current(void) {
  return (struct pbl_thread *)0x7417;
}

#define FAKES(FAKE)                             \
  FAKE(prefs_private_lock)                      \
  FAKE(prefs_private_unlock)                    \
  FAKE(prefs_private_handle_blob_db_event)      \
  FAKE(alerts_preferences_lock)                 \
  FAKE(alerts_preferences_unlock)               \
  FAKE(alerts_preferences_handle_blob_db_event) \
  FAKE(blob_db_sync_db)

static bool s_phone_connected;
static bool s_phone_supports_sync;
static uint8_t s_last_event_key[64];
static int s_last_event_key_len;

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return s_phone_connected ? (struct pbl_pp_session *)1 : nullptr;
}

void app_session_get_system_capabilities(struct pbl_pp_capabilities *capabilities_out) {
  *capabilities_out = (struct pbl_pp_capabilities){0};
  capabilities_out->settings_sync_support = s_phone_supports_sync;
}

static void prv_record_event(PebbleBlobDBEvent *event) {
  pbl_test_assert_eq(event->db_id, BlobDBIdSettings);
  pbl_test_assert_eq(event->type, BlobDBEventTypeInsert);
  pbl_test_assert_lt(event->key_len, (int)sizeof(s_last_event_key));
  memcpy(s_last_event_key, event->key, event->key_len);
  s_last_event_key_len = event->key_len;
}

static int prv_raw_set(const char *name, int len, const void *key, size_t key_len, const void *val,
                       size_t val_len) {
  struct pbl_settings_file file;
  int ret = pbl_settings_open(&file, name, len);
  if (ret < 0) {
    return ret;
  }
  ret = pbl_settings_set(&file, key, key_len, val, val_len);
  pbl_settings_close(&file);
  return ret;
}

static int prv_raw_get(const char *name, int len, const void *key, size_t key_len, void *val,
                       size_t val_len) {
  struct pbl_settings_file file;
  int ret = pbl_settings_open(&file, name, len);
  if (ret < 0) {
    return ret;
  }
  ret = pbl_settings_get(&file, key, key_len, val, val_len);
  pbl_settings_close(&file);
  return ret;
}

static int prv_list_count(BlobDBDirtyItem *list) {
  int count = 0;
  for (ListNode *n = (ListNode *)list; n; n = list_get_next(n)) {
    count++;
  }
  return count;
}

static BlobDBDirtyItem *prv_list_find(BlobDBDirtyItem *list, const void *key, int key_len) {
  for (ListNode *n = (ListNode *)list; n; n = list_get_next(n)) {
    BlobDBDirtyItem *item = (BlobDBDirtyItem *)n;
    if (item->key_len == key_len && memcmp(item->key, key, key_len) == 0) {
      return item;
    }
  }
  return nullptr;
}

static void prv_list_free(BlobDBDirtyItem *list) {
  ListNode *n = (ListNode *)list;
  while (n) {
    ListNode *next = list_get_next(n);
    pbl_free(n);
    n = next;
  }
}

#define KEY(s)     (const uint8_t *)(s), (int)strlen(s)
#define KEY_NUL(s) (const uint8_t *)(s), (int)(strlen(s) + 1)

PBL_TEST_SETUP(settings_blob_db) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  prefs_private_handle_blob_db_event_fake.custom_fake = prv_record_event;
  alerts_preferences_handle_blob_db_event_fake.custom_fake = prv_record_event;
  s_phone_connected = true;
  s_phone_supports_sync = true;
  s_last_event_key_len = 0;

  fake_rtc_init(0, 1000);
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  settings_blob_db_init();
  // Registering the watches again must not chain them twice
  settings_blob_db_init();
}

PBL_TEST_TEARDOWN(settings_blob_db) {
  // Run what is left so that the next test can schedule a sync again
  fake_sys_work_callbacks_invoke_pending();
}

PBL_TEST(settings_blob_db, phone_supports_sync) {
  s_phone_supports_sync = true;
  pbl_test_assert(settings_blob_db_phone_supports_sync());
  s_phone_supports_sync = false;
  pbl_test_assert(!settings_blob_db_phone_supports_sync());
}

PBL_TEST(settings_blob_db, insert_shell_pref_without_null) {
  const uint8_t val = 1;
  pbl_test_assert_eq(settings_blob_db_insert(KEY("clock24h"), &val, sizeof(val)), 0);

  // Stored under the canonical key, with the trailing null
  uint8_t stored = 0;
  pbl_test_assert_eq(
      prv_raw_get(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY_NUL("clock24h"), &stored, 1), 0);
  pbl_test_assert_eq(stored, 1);

  pbl_test_assert_eq(prefs_private_lock_fake.call_count, 1);
  pbl_test_assert_eq(prefs_private_unlock_fake.call_count, 1);
  pbl_test_assert_eq(prefs_private_handle_blob_db_event_fake.call_count, 1);
  pbl_test_assert_eq(alerts_preferences_handle_blob_db_event_fake.call_count, 0);
  pbl_test_assert_eq(s_last_event_key_len, (int)strlen("clock24h") + 1);
  pbl_test_assert_mem_eq(s_last_event_key, "clock24h", strlen("clock24h") + 1);

  // Phone-originated writes are not synced back
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
  bool dirty = true;
  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  pbl_test_assert(!dirty);
}

PBL_TEST(settings_blob_db, insert_and_read_both_key_forms) {
  const uint32_t val = 4242;
  pbl_test_assert_eq(
      settings_blob_db_insert(KEY_NUL("lightTimeoutMs"), (const uint8_t *)&val, sizeof(val)), 0);

  pbl_test_assert_eq(settings_blob_db_get_len(KEY("lightTimeoutMs")), sizeof(val));
  pbl_test_assert_eq(settings_blob_db_get_len(KEY_NUL("lightTimeoutMs")), sizeof(val));

  uint32_t out = 0;
  pbl_test_assert_eq(settings_blob_db_read(KEY("lightTimeoutMs"), (uint8_t *)&out, sizeof(out)), 0);
  pbl_test_assert_eq(out, val);
  out = 0;
  pbl_test_assert_eq(settings_blob_db_read(KEY_NUL("lightTimeoutMs"), (uint8_t *)&out, sizeof(out)),
                     0);
  pbl_test_assert_eq(out, val);
}

PBL_TEST(settings_blob_db, insert_notif_pref_strips_null) {
  const uint8_t val = 3;
  pbl_test_assert_eq(settings_blob_db_insert(KEY_NUL("vibeIntensity"), &val, sizeof(val)), 0);

  // The notif prefs owner reads keys without the trailing null
  uint8_t stored = 0;
  pbl_test_assert_eq(
      prv_raw_get(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, KEY("vibeIntensity"), &stored, 1),
      0);
  pbl_test_assert_eq(stored, 3);

  pbl_test_assert_eq(alerts_preferences_lock_fake.call_count, 1);
  pbl_test_assert_eq(alerts_preferences_unlock_fake.call_count, 1);
  pbl_test_assert_eq(alerts_preferences_handle_blob_db_event_fake.call_count, 1);
  pbl_test_assert_eq(prefs_private_handle_blob_db_event_fake.call_count, 0);
  pbl_test_assert_eq(s_last_event_key_len, (int)strlen("vibeIntensity"));

  pbl_test_assert_eq(settings_blob_db_get_len(KEY_NUL("vibeIntensity")), 1);
  stored = 0;
  pbl_test_assert_eq(settings_blob_db_read(KEY("vibeIntensity"), &stored, 1), 0);
  pbl_test_assert_eq(stored, 3);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
}

PBL_TEST(settings_blob_db, insert_rejects_non_whitelisted) {
  const uint8_t val = 1;
  pbl_test_assert_eq(settings_blob_db_insert(KEY("btPairing"), &val, sizeof(val)), -ENOTSUP);
  // A prefix or extension of a whitelisted key is not whitelisted
  pbl_test_assert_eq(settings_blob_db_insert(KEY("clock24"), &val, sizeof(val)), -ENOTSUP);
  pbl_test_assert_eq(settings_blob_db_insert(KEY("clock24hX"), &val, sizeof(val)), -ENOTSUP);
  // Longer than the log buffer
  char long_key[200];
  memset(long_key, 'k', sizeof(long_key));
  pbl_test_assert_eq(
      settings_blob_db_insert((const uint8_t *)long_key, sizeof(long_key), &val, sizeof(val)),
      -ENOTSUP);

  pbl_test_assert_eq(
      settings_blob_db_insert_with_timestamp(KEY("btPairing"), &val, sizeof(val), 2000), -ENOTSUP);
  pbl_test_assert_eq(settings_blob_db_delete(KEY("btPairing")), -ENOTSUP);
  pbl_test_assert_eq(prefs_private_lock_fake.call_count, 0);
  pbl_test_assert_eq(alerts_preferences_lock_fake.call_count, 0);
}

PBL_TEST(settings_blob_db, insert_invalid_value) {
  // An empty value is a delete of a record that doesn't exist; a too long one is refused
  static uint8_t big[PBL_SETTINGS_VAL_MAX_LEN + 1];
  pbl_test_assert_lt(settings_blob_db_insert(KEY("clock24h"), big, sizeof(big)), 0);
  pbl_test_assert_eq(prefs_private_handle_blob_db_event_fake.call_count, 0);
  pbl_test_assert_eq(prefs_private_unlock_fake.call_count, 1);

  pbl_test_assert_lt(
      settings_blob_db_insert_with_timestamp(KEY("clock24h"), big, sizeof(big), 2000), 0);
  pbl_test_assert_eq(prefs_private_handle_blob_db_event_fake.call_count, 0);
}

PBL_TEST(settings_blob_db, read_missing) {
  uint8_t out;
  pbl_test_assert_lt(settings_blob_db_get_len(KEY("clock24h")), 1);
  pbl_test_assert_lt(settings_blob_db_read(KEY("clock24h"), &out, 1), 0);
  pbl_test_assert_lt(settings_blob_db_read(KEY("vibeIntensity"), &out, 1), 0);
  // Unknown keys are looked up in the shell prefs file as is
  pbl_test_assert_lt(settings_blob_db_read(KEY("unknownKey"), &out, 1), 0);
}

PBL_TEST(settings_blob_db, delete) {
  const uint8_t val = 1;
  pbl_test_assert_eq(settings_blob_db_insert(KEY("clock24h"), &val, sizeof(val)), 0);
  pbl_test_assert_eq(settings_blob_db_insert(KEY("mask"), &val, sizeof(val)), 0);

  pbl_test_assert_eq(settings_blob_db_delete(KEY("clock24h")), 0);
  pbl_test_assert_eq(settings_blob_db_delete(KEY_NUL("mask")), 0);

  uint8_t out;
  pbl_test_assert_lt(settings_blob_db_read(KEY("clock24h"), &out, 1), 0);
  pbl_test_assert_lt(settings_blob_db_read(KEY("mask"), &out, 1), 0);
}

PBL_TEST(settings_blob_db, local_change_schedules_one_sync) {
  const uint8_t val = 1;
  // Watch-side writes, as the prefs owners do them
  pbl_test_assert_eq(prv_raw_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY_NUL("clock24h"),
                                 &val, sizeof(val)),
                     0);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
  pbl_test_assert_eq(prv_raw_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, KEY("vibeIntensity"),
                                 &val, sizeof(val)),
                     0);
  // Coalesced into the pending callback
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);

  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 1);
  pbl_test_assert_eq(blob_db_sync_db_fake.arg0_val, BlobDBIdSettings);

  // A new change schedules a new sync
  pbl_test_assert_eq(prv_raw_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY_NUL("clock24h"),
                                 &val, sizeof(val)),
                     0);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 2);
}

PBL_TEST(settings_blob_db, local_change_non_whitelisted) {
  const uint8_t val = 1;
  pbl_test_assert_eq(
      prv_raw_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY("btPairing"), &val, sizeof(val)),
      0);
  // A notif pref key written to the shell prefs file is not synced either
  pbl_test_assert_eq(prv_raw_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY("vibeIntensity"),
                                 &val, sizeof(val)),
                     0);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);

  BlobDBDirtyItem *list = settings_blob_db_get_dirty_list();
  pbl_test_assert(list != nullptr);
  pbl_test_assert_eq(prv_list_count(list), 1);
  pbl_test_assert(prv_list_find(list, KEY("vibeIntensity")) != nullptr);
  prv_list_free(list);
}

PBL_TEST(settings_blob_db, deferred_sync_skipped) {
  const uint8_t val = 1;

  s_phone_connected = false;
  pbl_test_assert_eq(prv_raw_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY_NUL("clock24h"),
                                 &val, sizeof(val)),
                     0);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 0);

  s_phone_connected = true;
  s_phone_supports_sync = false;
  pbl_test_assert_eq(prv_raw_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY_NUL("clock24h"),
                                 &val, sizeof(val)),
                     0);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert_eq(blob_db_sync_db_fake.call_count, 0);
}

PBL_TEST(settings_blob_db, dirty_list_and_mark_synced) {
  const uint8_t val = 1;
  bool dirty = true;
  pbl_test_assert(settings_blob_db_get_dirty_list() == nullptr);
  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  pbl_test_assert(!dirty);

  fake_rtc_init(0, 1111);
  pbl_test_assert_eq(prv_raw_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY_NUL("clock24h"),
                                 &val, sizeof(val)),
                     0);
  pbl_test_assert_eq(
      prv_raw_set(SHELL_PREFS_FILE_NAME, SHELL_PREFS_FILE_LEN, KEY("btPairing"), &val, sizeof(val)),
      0);
  fake_rtc_init(0, 2222);
  pbl_test_assert_eq(
      prv_raw_set(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, KEY("mask"), &val, sizeof(val)), 0);
  // Synced records are left out
  pbl_test_assert_eq(settings_blob_db_insert(KEY("darkMode"), &val, sizeof(val)), 0);

  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  pbl_test_assert(dirty);

  BlobDBDirtyItem *list = settings_blob_db_get_dirty_list();
  pbl_test_assert_eq(prv_list_count(list), 2);
  BlobDBDirtyItem *item = prv_list_find(list, KEY_NUL("clock24h"));
  pbl_test_assert(item != nullptr);
  pbl_test_assert_eq(item->last_updated, 1111);
  item = prv_list_find(list, KEY("mask"));
  pbl_test_assert(item != nullptr);
  pbl_test_assert_eq(item->last_updated, 2222);
  // Shell prefs come first
  pbl_test_assert_eq(list->key_len, (int)strlen("clock24h") + 1);
  prv_list_free(list);

  pbl_test_assert_eq(settings_blob_db_mark_synced(KEY_NUL("clock24h")), 0);
  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  // Only the notif pref is left
  pbl_test_assert(dirty);
  list = settings_blob_db_get_dirty_list();
  pbl_test_assert_eq(prv_list_count(list), 1);
  pbl_test_assert(prv_list_find(list, KEY("mask")) != nullptr);
  prv_list_free(list);

  pbl_test_assert_eq(settings_blob_db_mark_synced(KEY("mask")), 0);
  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  pbl_test_assert(!dirty);
  pbl_test_assert(settings_blob_db_get_dirty_list() == nullptr);

  pbl_test_assert_eq(settings_blob_db_mark_synced(KEY("lightEnabled")), -ENOENT);
}

PBL_TEST(settings_blob_db, mark_all_dirty) {
  const uint8_t val = 1;
  // Nothing written yet: the notif prefs file doesn't exist either
  pbl_test_assert_eq(settings_blob_db_mark_all_dirty(), 0);

  fake_rtc_init(0, 1500);
  pbl_test_assert_eq(settings_blob_db_insert(KEY("clock24h"), &val, sizeof(val)), 0);
  pbl_test_assert_eq(settings_blob_db_insert(KEY("mask"), &val, sizeof(val)), 0);
  bool dirty = true;
  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  pbl_test_assert(!dirty);

  pbl_test_assert_eq(settings_blob_db_mark_all_dirty(), 0);
  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  pbl_test_assert(dirty);

  BlobDBDirtyItem *list = settings_blob_db_get_dirty_list();
  pbl_test_assert_eq(prv_list_count(list), 2);
  // The timestamps are kept
  pbl_test_assert_eq(prv_list_find(list, KEY_NUL("clock24h"))->last_updated, 1500);
  pbl_test_assert_eq(prv_list_find(list, KEY("mask"))->last_updated, 1500);
  prv_list_free(list);

  uint8_t out = 0;
  pbl_test_assert_eq(settings_blob_db_read(KEY("clock24h"), &out, 1), 0);
  pbl_test_assert_eq(out, 1);
}

PBL_TEST(settings_blob_db, insert_with_timestamp) {
  uint8_t val = 1;
  fake_rtc_init(0, 5000);
  pbl_test_assert_eq(settings_blob_db_insert(KEY("clock24h"), &val, sizeof(val)), 0);
  pbl_test_assert_eq(settings_blob_db_insert(KEY("mask"), &val, sizeof(val)), 0);
  prefs_private_handle_blob_db_event_fake.call_count = 0;
  alerts_preferences_handle_blob_db_event_fake.call_count = 0;

  // Older phone data loses
  val = 2;
  pbl_test_assert_eq(settings_blob_db_insert_with_timestamp(KEY("clock24h"), &val, 1, 4999),
                     -ESTALE);
  pbl_test_assert_eq(settings_blob_db_insert_with_timestamp(KEY_NUL("mask"), &val, 1, 4999),
                     -ESTALE);
  pbl_test_assert_eq(prefs_private_unlock_fake.call_count, prefs_private_lock_fake.call_count);
  pbl_test_assert_eq(alerts_preferences_unlock_fake.call_count,
                     alerts_preferences_lock_fake.call_count);
  uint8_t out = 0;
  pbl_test_assert_eq(settings_blob_db_read(KEY("clock24h"), &out, 1), 0);
  pbl_test_assert_eq(out, 1);
  pbl_test_assert_eq(prefs_private_handle_blob_db_event_fake.call_count, 0);

  // Equal or newer phone data wins
  pbl_test_assert_eq(settings_blob_db_insert_with_timestamp(KEY("clock24h"), &val, 1, 5000), 0);
  pbl_test_assert_eq(settings_blob_db_read(KEY("clock24h"), &out, 1), 0);
  pbl_test_assert_eq(out, 2);
  pbl_test_assert_eq(prefs_private_handle_blob_db_event_fake.call_count, 1);

  pbl_test_assert_eq(settings_blob_db_insert_with_timestamp(KEY_NUL("mask"), &val, 1, 6000), 0);
  pbl_test_assert_eq(settings_blob_db_read(KEY("mask"), &out, 1), 0);
  pbl_test_assert_eq(out, 2);
  pbl_test_assert_eq(alerts_preferences_handle_blob_db_event_fake.call_count, 1);
  pbl_test_assert_eq(s_last_event_key_len, (int)strlen("mask"));

  // A new key is inserted whatever its timestamp
  pbl_test_assert_eq(settings_blob_db_insert_with_timestamp(KEY("darkMode"), &val, 1, 1), 0);
  // It keeps the phone's timestamp, not the watch clock (5000), so another write at it isn't stale
  val = 3;
  pbl_test_assert_eq(settings_blob_db_insert_with_timestamp(KEY("darkMode"), &val, 1, 1), 0);
  pbl_test_assert_eq(settings_blob_db_read(KEY("darkMode"), &out, 1), 0);
  pbl_test_assert_eq(out, 3);

  // Inserted records are synced
  bool dirty = true;
  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  pbl_test_assert(!dirty);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
}

PBL_TEST(settings_blob_db, flush) {
  pbl_test_assert_eq(settings_blob_db_flush(), 0);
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

PBL_TEST(settings_blob_db, open_failure) {
  prv_fill_fs();

  uint8_t val = 1;
  bool dirty = true;
  pbl_test_assert_lt(settings_blob_db_insert(KEY("clock24h"), &val, 1), 0);
  pbl_test_assert_lt(settings_blob_db_insert(KEY("mask"), &val, 1), 0);
  pbl_test_assert_lt(settings_blob_db_insert_with_timestamp(KEY("clock24h"), &val, 1, 1), 0);
  pbl_test_assert_lt(settings_blob_db_get_len(KEY("clock24h")), 0);
  pbl_test_assert_lt(settings_blob_db_read(KEY("clock24h"), &val, 1), 0);
  pbl_test_assert_lt(settings_blob_db_delete(KEY("clock24h")), 0);
  pbl_test_assert_lt(settings_blob_db_mark_synced(KEY("clock24h")), 0);
  pbl_test_assert_lt(settings_blob_db_mark_all_dirty(), 0);
  pbl_test_assert(settings_blob_db_get_dirty_list() == nullptr);
  pbl_test_assert_eq(settings_blob_db_is_dirty(&dirty), 0);
  pbl_test_assert(!dirty);

  pbl_test_assert_eq(prefs_private_unlock_fake.call_count, prefs_private_lock_fake.call_count);
  pbl_test_assert_eq(alerts_preferences_unlock_fake.call_count,
                     alerts_preferences_lock_fake.call_count);
  pbl_test_assert_eq(prefs_private_handle_blob_db_event_fake.call_count, 0);
}

PBL_TEST(settings_blob_db, call_backlight_routes_to_notification_preferences) {
  const uint8_t disabled = 0;
  pbl_test_assert_eq(settings_blob_db_insert(KEY("callBacklight"), &disabled, 1), 0);

  const uint8_t invalid = 2;
  const uint8_t enabled[] = {1, 0};
  pbl_test_assert_eq(settings_blob_db_insert(KEY("callBacklight"), &invalid, 1), -EINVAL);
  pbl_test_assert_eq(settings_blob_db_insert(KEY("callBacklight"), enabled, 0), -EINVAL);
  pbl_test_assert_eq(settings_blob_db_insert(KEY("callBacklight"), enabled, 2), -EINVAL);
  pbl_test_assert_eq(
      settings_blob_db_insert_with_timestamp(KEY_NUL("callBacklight"), &invalid, 1, 2000), -EINVAL);
  pbl_test_assert_eq(
      settings_blob_db_insert_with_timestamp(KEY_NUL("callBacklight"), enabled, 0, 2000), -EINVAL);
  pbl_test_assert_eq(
      settings_blob_db_insert_with_timestamp(KEY_NUL("callBacklight"), enabled, 2, 2000), -EINVAL);
  pbl_test_assert_eq(alerts_preferences_handle_blob_db_event_fake.call_count, 1);

  // Reopen the backing file to check what will be restored on boot.
  uint8_t stored = 1;
  pbl_test_assert_eq(settings_blob_db_get_len(KEY("callBacklight")), 1);
  pbl_test_assert_eq(
      prv_raw_get(NOTIF_PREFS_FILE_NAME, NOTIF_PREFS_FILE_LEN, KEY("callBacklight"), &stored, 1),
      0);
  pbl_test_assert_eq(stored, disabled);
}
