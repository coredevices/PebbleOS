/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl_test.h>

// Fakes
/////////////
#include <fake_blobdb.h>
#include <fake_pbl_malloc.h>
#include <fake_sys_work.h>
#include <fake_work.h>

// Stubs
/////////////

// FW Includes
///////////////
#include <pbl/pp/session.h>
#include <pbl/util/size.h>

#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/sync.h>
#include <pebble/services/blob_db/util.h>

// Writebacks counter
////////////////////////

static int s_num_writebacks;
static int s_num_until_timeout;

void blob_db_endpoint_send_sync_done(BlobDBId db_id) {
  return;
}

static void prv_handle_response_from_phone(void *data) {
  s_num_writebacks++;
  BlobDBSyncSession *session = data;
  blob_db_sync_next(session);
}

static void prv_generate_responses_from_phone(void) {
  while (fake_sys_work_count_callbacks()) {
    fake_sys_work_callbacks_invoke_pending();
  }
}

// Capabilities of the phone
static bool s_time64;
static int s_capability_reads;
static const struct pbl_pp_session *s_capability_session;

bool pbl_pp_session_has_capability(const struct pbl_pp_session *session,
                                   enum pbl_pp_capability capability) {
  s_capability_reads++;
  s_capability_session = session;
  return (capability == PBL_PP_CAP_TIME64) ? s_time64 : true;
}

static int s_writeback_val_len;
static bool s_writeback_time64;
static struct pbl_pp_session *s_writeback_session;

BlobDBToken blob_db_endpoint_send_writeback(struct pbl_pp_session *phone, BlobDBId db_id,
                                            time_t last_updated, const void *key, int key_len,
                                            const void *val, int val_len, bool time64) {
  s_writeback_val_len = val_len;
  s_writeback_time64 = time64;
  s_writeback_session = phone;
  BlobDBSyncSession *session = blob_db_sync_get_session_for_id(db_id);
  pbl_test_assert(session != nullptr);
  if (s_num_until_timeout != 0 && s_num_writebacks >= s_num_until_timeout) {
    // Don't respond - simulates timeout (message lost/no response from phone)
  } else {
    pbl_sys_work_call(prv_handle_response_from_phone, session);
  }

  return 12345;
}

BlobDBToken blob_db_endpoint_send_write(struct pbl_pp_session *phone, BlobDBId db_id,
                                        time_t last_updated, const void *key, int key_len,
                                        const void *val, int val_len, bool time64) {
  return 0;
}

// Tests
////////////////////////

PBL_TEST_SETUP(blob_db_sync) {
  fake_blob_db_set_id(BlobDBIdTest);
  blob_db_init_dbs();
  s_num_until_timeout = 0;
  s_num_writebacks = 0;
  s_time64 = true;
}

PBL_TEST_TEARDOWN(blob_db_sync) {
  blob_db_flush(BlobDBIdTest);
  fake_sys_work_callbacks_cleanup();
  fake_wallclock_work_cleanup();
}

PBL_TEST(blob_db_sync, no_dirty) {
  uint8_t ids[NumBlobDBs];
  uint8_t num_ids;
  blob_db_get_dirty_dbs(ids, &num_ids);
  pbl_test_assert_eq(num_ids, 0);
  pbl_test_assert(blob_db_get_dirty_list(BlobDBIdTest) == nullptr);

  // insert one
  char *key = "key";
  char *value = "value";
  pbl_test_assert_eq(0, blob_db_insert(BlobDBIdTest, (uint8_t *)key, strlen(key), (uint8_t *)value,
                                       strlen(value)));
  blob_db_get_dirty_dbs(ids, &num_ids);
  pbl_test_assert_eq(num_ids, 1);
  pbl_test_assert(blob_db_get_dirty_list(BlobDBIdTest) != nullptr);

  // mark it synced
  pbl_test_assert_eq(0, blob_db_mark_synced(BlobDBIdTest, (uint8_t *)key, strlen(key)));
  blob_db_get_dirty_dbs(ids, &num_ids);
  pbl_test_assert_eq(num_ids, 0);
  pbl_test_assert(blob_db_get_dirty_list(BlobDBIdTest) == nullptr);
}

static bool prv_list_key_comparator(ListNode *cur_node, void *data) {
  BlobDBDirtyItem *dirty_item = (BlobDBDirtyItem *)cur_node;
  char *key = data;
  return (memcmp(dirty_item->key, key, dirty_item->key_len) == 0);
}

PBL_TEST(blob_db_sync, dirty_list) {
  uint8_t ids[NumBlobDBs];
  uint8_t num_ids;
  blob_db_get_dirty_dbs(ids, &num_ids);
  pbl_test_assert_eq(num_ids, 0);
  BlobDBDirtyItem *dirty_list = blob_db_get_dirty_list(BlobDBIdTest);
  pbl_test_assert(dirty_list == nullptr);
  blob_db_util_free_dirty_list(dirty_list);

  char *keys[] = {"key1", "key2", "key3", "key4", "key5"};
  int key_len = strlen(keys[0]);
  char *values[] = {"val1", "val2", "val3", "val4", "val5"};
  int value_len = strlen(values[0]);

  // insert all keys
  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    blob_db_insert(BlobDBIdTest, (uint8_t *)keys[i], key_len, (uint8_t *)values[i], value_len);
  }

  // check the dirty list
  blob_db_get_dirty_dbs(ids, &num_ids);
  pbl_test_assert_eq(num_ids, 1);
  dirty_list = blob_db_get_dirty_list(BlobDBIdTest);
  pbl_test_assert_eq(list_count(&dirty_list->node), PBL_ARRAY_SIZE(keys));

  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    pbl_test_assert(list_find(&dirty_list->node, prv_list_key_comparator, keys[i]) != nullptr);
  }

  blob_db_util_free_dirty_list(dirty_list);

  // mark one as synced and re-check
  for (int synced_idx = 1; synced_idx < PBL_ARRAY_SIZE(keys); ++synced_idx) {
    blob_db_mark_synced(BlobDBIdTest, (uint8_t *)keys[synced_idx - 1], key_len);
    dirty_list = blob_db_get_dirty_list(BlobDBIdTest);
    pbl_test_assert_eq(list_count(&dirty_list->node), PBL_ARRAY_SIZE(keys) - synced_idx);
    for (int i = synced_idx; i < PBL_ARRAY_SIZE(keys); ++i) {
      pbl_test_assert(list_find(&dirty_list->node, prv_list_key_comparator, keys[i]) != nullptr);
    }
    blob_db_util_free_dirty_list(dirty_list);
  }
}

PBL_TEST(blob_db_sync, sync_all) {
  char *keys[] = {"key1", "key2", "key3", "key4", "key5"};
  int key_len = strlen(keys[0]);
  char *values[] = {"val1", "val2", "val3", "val4", "val5"};
  int value_len = strlen(values[0]);

  // insert all keys
  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    blob_db_insert(BlobDBIdTest, (uint8_t *)keys[i], key_len, (uint8_t *)values[i], value_len);
  }

  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);
  prv_generate_responses_from_phone();

  pbl_test_assert_eq(s_num_writebacks, 5);
}

PBL_TEST(blob_db_sync, layout_for_the_phone) {
  blob_db_insert(BlobDBIdTest, (uint8_t *)"key1", 4, (uint8_t *)"val1", 4);

  // One capability read decides both the value layout and the command
  s_time64 = false;
  s_capability_reads = 0;
  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);
  pbl_test_assert_eq(s_capability_reads, 1);
  // Sent to the session the capability was read from
  pbl_test_assert(s_writeback_session != nullptr);
  pbl_test_assert(s_writeback_session == s_capability_session);
  pbl_test_assert(!s_writeback_time64);
  pbl_test_assert_eq(s_writeback_val_len, 3);
  prv_generate_responses_from_phone();

  blob_db_insert(BlobDBIdTest, (uint8_t *)"key1", 4, (uint8_t *)"val1", 4);
  s_time64 = true;
  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);
  pbl_test_assert(s_writeback_time64);
  pbl_test_assert_eq(s_writeback_val_len, 4);
  prv_generate_responses_from_phone();
}

PBL_TEST(blob_db_sync, sync_oom) {
  char *keys[] = {"key1", "key2", "key3", "key4", "key5"};
  int key_len = strlen(keys[0]);
  char *values[] = {"val1", "val2", "val3", "val4", "val5"};
  int value_len = strlen(values[0]);

  // insert all keys
  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    blob_db_insert(BlobDBIdTest, (uint8_t *)keys[i], key_len, (uint8_t *)values[i], value_len);
  }

  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);

  // We have built the dirty list, add more entries.
  // This mimics us performing writes while the sync is ongoing or not having enough memory to
  // build the initial list
  char *extra_keys[] = {"keyA", "keyB"};
  char *extra_values[] = {"valA", "valB"};
  for (int i = 0; i < PBL_ARRAY_SIZE(extra_keys); ++i) {
    blob_db_insert(BlobDBIdTest, (uint8_t *)extra_keys[i], key_len, (uint8_t *)extra_values[i],
                   value_len);
  }

  prv_generate_responses_from_phone();

  pbl_test_assert_eq(s_num_writebacks, 7);
}

PBL_TEST(blob_db_sync, sync_some) {
  char *keys[] = {"key1", "key2", "key3", "key4", "key5"};
  int key_len = strlen(keys[0]);
  char *values[] = {"val1", "val2", "val3", "val4", "val5"};
  int value_len = strlen(values[0]);

  // insert all keys, mark some as synced
  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    blob_db_insert(BlobDBIdTest, (uint8_t *)keys[i], key_len, (uint8_t *)values[i], value_len);
    // choose two that are not consecutive, that leaves 3 still to be synced
    if (i == 1 || i == 3) {
      blob_db_mark_synced(BlobDBIdTest, (uint8_t *)keys[i], key_len);
    }
  }

  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);
  prv_generate_responses_from_phone();

  pbl_test_assert_eq(s_num_writebacks, 3);
}

PBL_TEST(blob_db_sync, timeout_and_retry) {
  char *keys[] = {"key1", "key2", "key3", "key4", "key5"};
  int key_len = strlen(keys[0]);
  char *values[] = {"val1", "val2", "val3", "val4", "val5"};
  int value_len = strlen(values[0]);

  // insert all keys, mark some as synced
  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    blob_db_insert(BlobDBIdTest, (uint8_t *)keys[i], key_len, (uint8_t *)values[i], value_len);
  }

  s_num_until_timeout = 3;
  s_num_writebacks = 0;
  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);
  prv_generate_responses_from_phone();
  pbl_test_assert_eq(s_num_writebacks, s_num_until_timeout);

  // Cancel the timed-out session so we can start a fresh sync
  BlobDBSyncSession *session = blob_db_sync_get_session_for_id(BlobDBIdTest);
  pbl_test_assert(session != nullptr);
  blob_db_sync_cancel(session);

  s_num_until_timeout = 0;
  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);
  prv_generate_responses_from_phone();
  pbl_test_assert_eq(s_num_writebacks, 5);
}

PBL_TEST(blob_db_sync, sync_while_syncing) {
  char *keys[] = {"key1", "key2", "key3", "key4", "key5"};
  int key_len = strlen(keys[0]);
  char *values[] = {"val1", "val2", "val3", "val4", "val5"};
  int value_len = strlen(values[0]);

  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    blob_db_insert(BlobDBIdTest, (uint8_t *)keys[i], key_len, (uint8_t *)values[i], value_len);
  }

  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);

  // We should throw an error if we get a sync while a db sync in in progress
  int net_allocs = fake_pbl_malloc_num_net_allocs();
  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == -EBUSY);
  pbl_test_assert_eq(fake_pbl_malloc_num_net_allocs(), net_allocs);

  // Generate some responses so the sync session gets cleaned up
  prv_generate_responses_from_phone();
}

static BlobDBSyncSession *prv_start_sync_with_two_keys(void) {
  char *keys[] = {"key1", "key2"};
  int key_len = strlen(keys[0]);
  char *values[] = {"val1", "val2"};
  int value_len = strlen(values[0]);

  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    blob_db_insert(BlobDBIdTest, (uint8_t *)keys[i], key_len, (uint8_t *)values[i], value_len);
  }

  pbl_test_assert(blob_db_sync_db(BlobDBIdTest) == 0);
  BlobDBSyncSession *session = blob_db_sync_get_session_for_id(BlobDBIdTest);
  pbl_test_assert(session != nullptr);
  return session;
}

// The timers fire on the high priority work queue and hop to SysWorkq before touching
// the session. If the sync completes or is cancelled in that window the session
// is freed, so the deferred half must detect that instead of dereferencing it.
PBL_TEST(blob_db_sync, stale_timeout_callback_after_cancel) {
  BlobDBSyncSession *session = prv_start_sync_with_two_keys();

  // Drop the harness' pending phone response; exercise the timeout path alone.
  fake_sys_work_callbacks_cleanup();

  fake_wallclock_work_fire(&session->timeout_timer);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);

  blob_db_sync_cancel(session);
  pbl_test_assert(blob_db_sync_get_session_for_id(BlobDBIdTest) == nullptr);

  s_num_writebacks = 0;
  fake_sys_work_callbacks_invoke_pending();

  // The stale callback must not resurrect the session or send anything.
  pbl_test_assert_eq(s_num_writebacks, 0);
  pbl_test_assert(blob_db_sync_get_session_for_id(BlobDBIdTest) == nullptr);
}

PBL_TEST(blob_db_sync, stale_abandon_callback_after_cancel) {
  // Keep the phone silent: a response would complete the sync and disarm the
  // abandon timer before we can exercise it.
  s_num_until_timeout = 1;
  s_num_writebacks = 1;

  BlobDBSyncSession *session = prv_start_sync_with_two_keys();
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);

  // A timeout schedules the abandon timer.
  fake_wallclock_work_fire(&session->timeout_timer);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert(pbl_wallclock_work_is_running(&session->abandon_timer));
  fake_wallclock_work_fire(&session->abandon_timer);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);

  // Session goes away before the abandon callback runs; it must not free twice.
  blob_db_sync_cancel(session);
  fake_sys_work_callbacks_invoke_pending();
  pbl_test_assert(blob_db_sync_get_session_for_id(BlobDBIdTest) == nullptr);
}

// A stale id must never resolve to a *different* session that happened to reuse
// the freed allocation.
PBL_TEST(blob_db_sync, stale_callback_does_not_match_new_session) {
  BlobDBSyncSession *session = prv_start_sync_with_two_keys();
  const uint32_t first_id = session->session_id;

  fake_sys_work_callbacks_cleanup();
  fake_wallclock_work_fire(&session->timeout_timer);
  blob_db_sync_cancel(session);

  // A fresh session for the same db, potentially at the same address.
  BlobDBSyncSession *new_session = prv_start_sync_with_two_keys();
  pbl_test_assert(new_session->session_id != first_id);

  s_num_writebacks = 0;
  fake_sys_work_callbacks_invoke_pending();

  // The new session syncs to completion; the stale timeout must not have
  // driven it (which would double-send the first item).
  pbl_test_assert_eq(s_num_writebacks, 2);
}

static void prv_fill_stop_return_session(BlobDBId id) {
  char *keys[] = {"key1", "key2", "key3", "key4", "key5"};
  int key_len = strlen(keys[0]);
  char *values[] = {"val1", "val2", "val3", "val4", "val5"};
  int value_len = strlen(values[0]);

  fake_blob_db_set_id(id);
  blob_db_init_dbs();
  for (int i = 0; i < PBL_ARRAY_SIZE(keys); ++i) {
    blob_db_insert(id, (uint8_t *)keys[i], key_len, (uint8_t *)values[i], value_len);
  }
  s_num_writebacks = 0;
  pbl_test_assert(blob_db_sync_db(id) == 0);
}

PBL_TEST(blob_db_sync, find_session) {
  // create a few sync sessions
  prv_fill_stop_return_session(BlobDBIdTest);
  prv_fill_stop_return_session(BlobDBIdPins);
  prv_fill_stop_return_session(BlobDBIdReminders);

  // check we can conjure them by id
  BlobDBSyncSession *test_session = blob_db_sync_get_session_for_id(BlobDBIdTest);
  pbl_test_assert(test_session);
  pbl_test_assert_eq(test_session->db_id, BlobDBIdTest);
  BlobDBSyncSession *pins_session = blob_db_sync_get_session_for_id(BlobDBIdPins);
  pbl_test_assert(pins_session);
  pbl_test_assert_eq(pins_session->db_id, BlobDBIdPins);
  BlobDBSyncSession *reminders_session = blob_db_sync_get_session_for_id(BlobDBIdReminders);
  pbl_test_assert(reminders_session);
  pbl_test_assert_eq(reminders_session->db_id, BlobDBIdReminders);

  test_session->current_token = 1;
  pins_session->current_token = 2;
  reminders_session->current_token = 3;

  // check we can conjure them by token
  pbl_test_assert(test_session == blob_db_sync_get_session_for_token(1));
  pbl_test_assert(pins_session == blob_db_sync_get_session_for_token(2));
  pbl_test_assert(reminders_session == blob_db_sync_get_session_for_token(3));

  // Cancel the sync sessions so they get cleaned up
  blob_db_sync_cancel(test_session);
  blob_db_sync_cancel(pins_session);
  blob_db_sync_cancel(reminders_session);

  // reset fake blob db so cleanup doesn't assert
  fake_blob_db_set_id(BlobDBIdTest);
  blob_db_init_dbs();
}
