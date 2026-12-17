/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <fake_pebble_tasks.h>
#include <pbl_test.h>
#include <pebble/services/blob_db/api.h>

// More changes than are kept, and than a task may have queued
#define BURST 40

static void *s_published;

void pbl_wire_publish(struct pbl_wire_channel *chan, void *data) {
  pbl_test_assert_ptr_eq(chan, &blob_db_chan);
  s_published = data;
}

static void *prv_put(BlobDBEventType type, BlobDBId db_id, const uint8_t *key, int key_len) {
  s_published = nullptr;
  blob_db_event_put(type, db_id, key, key_len);
  pbl_test_assert(s_published != nullptr);
  return s_published;
}

//! Puts a change, then enough of them to replace it.
static void *prv_put_lost(void *burst[BURST]) {
  const uint8_t key = 0;
  void *lost = prv_put(BlobDBEventTypeInsert, BlobDBIdPins, &key, sizeof(key));
  for (int i = 0; i < BURST; i++) {
    const uint8_t burst_key = i;
    burst[i] = prv_put(BlobDBEventTypeInsert, BlobDBIdPins, &burst_key, sizeof(burst_key));
  }
  return lost;
}

PBL_TEST_SETUP(blob_db_api) {
  stub_pebble_tasks_set_current(PebbleTask_Main);
}

PBL_TEST(blob_db_api, change_is_copied) {
  uint8_t key[16];
  for (size_t i = 0; i < sizeof(key); i++) {
    key[i] = 0x80 + i;
  }
  void *data = prv_put(BlobDBEventTypeDelete, BlobDBIdReminders, key, sizeof(key));

  // The key of the publisher need not outlive the change
  uint8_t expected[sizeof(key)];
  memcpy(expected, key, sizeof(key));
  memset(key, 0, sizeof(key));

  struct blob_db_change change;
  pbl_test_assert(blob_db_get_change(data, &change));
  pbl_test_assert(!change.lost);
  pbl_test_assert_eq(change.event.db_id, BlobDBIdReminders);
  pbl_test_assert_eq(change.event.type, BlobDBEventTypeDelete);
  pbl_test_assert_eq(change.event.key_len, sizeof(expected));
  pbl_test_assert_ptr_eq(change.event.key, change.key);
  pbl_test_assert_mem_eq(change.event.key, expected, sizeof(expected));
}

PBL_TEST(blob_db_api, change_without_key) {
  void *data = prv_put(BlobDBEventTypeFlush, BlobDBIdWeather, nullptr, 0);

  struct blob_db_change change;
  pbl_test_assert(blob_db_get_change(data, &change));
  pbl_test_assert(!change.lost);
  pbl_test_assert_eq(change.event.db_id, BlobDBIdWeather);
  pbl_test_assert_eq(change.event.type, BlobDBEventTypeFlush);
  pbl_test_assert_eq(change.event.key_len, 0);
  pbl_test_assert(change.event.key == nullptr);
}

PBL_TEST(blob_db_api, long_key_is_truncated) {
  uint8_t key[BLOB_DB_CHANGE_KEY_MAX + 10];
  for (size_t i = 0; i < sizeof(key); i++) {
    key[i] = i;
  }
  void *data = prv_put(BlobDBEventTypeInsert, BlobDBIdPrefs, key, sizeof(key));

  struct blob_db_change change;
  pbl_test_assert(blob_db_get_change(data, &change));
  pbl_test_assert_eq(change.event.key_len, BLOB_DB_CHANGE_KEY_MAX);
  pbl_test_assert_mem_eq(change.event.key, key, BLOB_DB_CHANGE_KEY_MAX);
}

PBL_TEST(blob_db_api, changes_are_told_apart) {
  const uint8_t first_key = 1;
  const uint8_t second_key = 2;
  void *first = prv_put(BlobDBEventTypeInsert, BlobDBIdPins, &first_key, sizeof(first_key));
  void *second = prv_put(BlobDBEventTypeDelete, BlobDBIdApps, &second_key, sizeof(second_key));
  pbl_test_assert(first != second);

  // In any order, and more than once
  struct blob_db_change change;
  pbl_test_assert(blob_db_get_change(second, &change));
  pbl_test_assert_eq(change.event.db_id, BlobDBIdApps);
  pbl_test_assert_eq(change.event.key[0], second_key);
  pbl_test_assert(blob_db_get_change(first, &change));
  pbl_test_assert_eq(change.event.db_id, BlobDBIdPins);
  pbl_test_assert_eq(change.event.key[0], first_key);
  pbl_test_assert(blob_db_get_change(first, &change));
  pbl_test_assert_eq(change.event.db_id, BlobDBIdPins);
}

PBL_TEST(blob_db_api, replaced_change_is_lost_once) {
  void *burst[BURST];
  void *lost = prv_put_lost(burst);

  struct blob_db_change change;
  memset(&change, 0xff, sizeof(change));
  pbl_test_assert(blob_db_get_change(lost, &change));
  pbl_test_assert(change.lost);
  pbl_test_assert_eq(change.event.key_len, 0);
  pbl_test_assert(change.event.key == nullptr);

  // Every subscriber of the task is told
  pbl_test_assert(blob_db_get_change(lost, &change));
  pbl_test_assert(change.lost);

  // The changes made by then need no other notice, kept or not
  int kept = 0;
  for (int i = 0; i < BURST; i++) {
    if (blob_db_get_change(burst[i], &change)) {
      pbl_test_assert(!change.lost);
      pbl_test_assert_eq(change.event.key[0], i);
      kept++;
    } else {
      pbl_test_assert_eq(kept, 0);
    }
  }
  pbl_test_assert_gt(kept, 0);
  pbl_test_assert_lt(kept, BURST);
}

PBL_TEST(blob_db_api, changes_lost_later_are_told_again) {
  void *burst[BURST];
  struct blob_db_change change;

  void *lost = prv_put_lost(burst);
  pbl_test_assert(blob_db_get_change(lost, &change));
  pbl_test_assert(change.lost);
  pbl_test_assert(!blob_db_get_change(burst[0], &change));

  lost = prv_put_lost(burst);
  pbl_test_assert(blob_db_get_change(lost, &change));
  pbl_test_assert(change.lost);
  pbl_test_assert(!blob_db_get_change(burst[0], &change));
}

PBL_TEST(blob_db_api, each_task_is_told_of_lost_changes) {
  void *burst[BURST];
  void *lost = prv_put_lost(burst);

  struct blob_db_change change;
  pbl_test_assert(blob_db_get_change(lost, &change));
  pbl_test_assert(change.lost);
  pbl_test_assert(!blob_db_get_change(burst[0], &change));

  stub_pebble_tasks_set_current(PebbleTask_App);
  pbl_test_assert(blob_db_get_change(lost, &change));
  pbl_test_assert(change.lost);
  pbl_test_assert(!blob_db_get_change(burst[0], &change));
  pbl_test_assert(blob_db_get_change(burst[BURST - 1], &change));
  pbl_test_assert(!change.lost);
}
