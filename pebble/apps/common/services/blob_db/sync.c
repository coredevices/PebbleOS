/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/session.h>
#include <pbl/util/list.h>
#include <pbl/util/misc.h>

#include <pebble/services/blob_db/endpoint.h>
#include <pebble/services/blob_db/sync.h>
#include <pebble/services/blob_db/util.h>

PBL_LOG_MODULE_DECLARE(service_blob_db, CONFIG_SERVICE_BLOB_DB_LOG_LEVEL);

#define SYNC_TIMEOUT_SECONDS         30
#define SYNC_ABANDON_TIMEOUT_SECONDS (5 * 60) // 5 minutes to fully abandon

//! Held across sends, so a phone response is looked up only once the token is stored.
static PBL_MUTEX_DEFINE(s_lock);
static BlobDBSyncSession *s_sync_sessions = nullptr;

//! Ids are handed out monotonically and never reused, so a stale id can never
//! resolve to a different session that happens to reuse the same allocation.
static uint32_t s_next_session_id = 1;

static void prv_send_writeback(BlobDBSyncSession *session);

static bool prv_session_uid_filter_callback(ListNode *node, void *data) {
  BlobDBSyncSession *session = (BlobDBSyncSession *)node;
  return session->session_id == (uint32_t)(uintptr_t)data;
}

//! The timers below hop to SysWorkq before touching the session, and by
//! then the sync may have finished or been cancelled and the session freed.
//! Resolve the id against the live list instead of trusting a raw pointer.
static BlobDBSyncSession *prv_find_live_session(void *session_id) {
  return (BlobDBSyncSession *)list_find((ListNode *)s_sync_sessions,
                                        prv_session_uid_filter_callback, session_id);
}

static bool prv_session_id_filter_callback(ListNode *node, void *data) {
  BlobDBId db_id = (BlobDBId)(uintptr_t)data;
  BlobDBSyncSession *session = (BlobDBSyncSession *)node;
  if (session->session_type == BlobDBSyncSessionTypeRecord) {
    return false;
  }
  return session->db_id == db_id;
}

static bool prv_session_token_filter_callback(ListNode *node, void *data) {
  uint16_t token = (uint16_t)(uintptr_t)data;
  BlobDBSyncSession *session = (BlobDBSyncSession *)node;
  return session->current_token == token;
}

static void prv_abandon_kernelbg_callback(void *data) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  BlobDBSyncSession *session = prv_find_live_session(data);
  if (!session) {
    // Sync finished or was cancelled between the timer firing and this callback
    pbl_mutex_unlock(&s_lock);
    return;
  }
  PBL_LOG_WRN("Blob DB Sync abandoned after extended timeout");
  blob_db_sync_cancel(session);
  pbl_mutex_unlock(&s_lock);
}

static void prv_abandon_timer_callback(struct pbl_work *work) {
  BlobDBSyncSession *session = PBL_CONTAINER_OF(work, BlobDBSyncSession, abandon_timer.work);
  pbl_sys_work_call(prv_abandon_kernelbg_callback, (void *)(uintptr_t)session->session_id);
}

static void prv_timeout_kernelbg_callback(void *data) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  BlobDBSyncSession *session = prv_find_live_session(data);
  if (!session) {
    pbl_mutex_unlock(&s_lock);
    return;
  }

  // Start the abandon timer if not already running
  if (!pbl_wallclock_work_is_running(&session->abandon_timer)) {
    pbl_wallclock_work_start(&pbl_sys_workq_high, &session->abandon_timer, 1,
                             SYNC_ABANDON_TIMEOUT_SECONDS);
  }

  // Retry sending the current item
  PBL_LOG_WRN("Blob DB Sync timeout, retrying (db %d)", session->db_id);
  session->state = BlobDBSyncSessionStateIdle;
  prv_send_writeback(session);
  pbl_mutex_unlock(&s_lock);
}

static void prv_timeout_timer_callback(struct pbl_work *work) {
  BlobDBSyncSession *session = PBL_CONTAINER_OF(work, BlobDBSyncSession, timeout_timer.work);
  pbl_sys_work_call(prv_timeout_kernelbg_callback, (void *)(uintptr_t)session->session_id);
}

static void prv_send_writeback(BlobDBSyncSession *session) {
  // we want to write-back the first item in the dirty list
  BlobDBDirtyItem *dirty_item = session->dirty_list;
  int item_size = blob_db_get_len(session->db_id, dirty_item->key, dirty_item->key_len);
  if (item_size == 0) {
    // item got removed during the sync. Go to the next one
    blob_db_sync_next(session);
    return;
  }

  struct pbl_pp_session *phone = pbl_pp_session_get_system();
  if (!phone) {
    PBL_LOG_DBG("Cancelling sync: No route to phone");
    blob_db_sync_cancel(session);
    return;
  }
  // Decided once, as the capabilities can arrive while the item is sent
  const bool time64 = pbl_pp_session_has_capability(phone, PBL_PP_CAP_TIME64);

  // read item into a temporary buffer
  void *item_buf = pbl_malloc_check(item_size);
  int rv = blob_db_read(session->db_id, dirty_item->key, dirty_item->key_len, item_buf, item_size);
  // Both blob_db_sync_next() and blob_db_sync_cancel() can free the session, so
  // neither it nor dirty_item may be touched after calling them.
  if (rv == -ENOENT) {
    // item was removed
    pbl_free(item_buf);
    blob_db_sync_next(session);
    return;
  } else if (rv < 0) {
    // something went terribly wrong
    PBL_LOG_ERR("Failed to read blob DB during sync. Error code: %d", rv);
    pbl_free(item_buf);
    blob_db_sync_cancel(session);
    return;
  }

  // WRITE and WRITEBACK carry values in the 32-bit layout, WRITE_64 and WRITEBACK_64 as stored
  if (!time64) {
    item_size = blob_db_narrow_time32(session->db_id, item_buf, item_size);
  }

  pbl_wallclock_work_start(&pbl_sys_workq_high, &session->timeout_timer, 1, SYNC_TIMEOUT_SECONDS);

  // only one writeback in flight at a time
  session->state = BlobDBSyncSessionStateWaitingForAck;

  if (session->session_type == BlobDBSyncSessionTypeDB) {
    session->current_token = blob_db_endpoint_send_writeback(
        phone, session->db_id, dirty_item->last_updated, dirty_item->key, dirty_item->key_len,
        item_buf, item_size, time64);
  } else {
    session->current_token = blob_db_endpoint_send_write(
        phone, session->db_id, dirty_item->last_updated, dirty_item->key, dirty_item->key_len,
        item_buf, item_size, time64);
  }

  pbl_free(item_buf);
}

BlobDBSyncSession *prv_create_sync_session(BlobDBId db_id, BlobDBDirtyItem *dirty_list,
                                           BlobDBSyncSessionType session_type) {
  BlobDBSyncSession *session = pbl_zalloc_check(sizeof(BlobDBSyncSession));
  session->state = BlobDBSyncSessionStateIdle;
  session->db_id = db_id;
  session->dirty_list = dirty_list;
  session->session_type = session_type;
  session->session_id = s_next_session_id++;
  if (s_next_session_id == 0) {
    s_next_session_id = 1; // 0 is reserved as "no session"
  }
  pbl_wallclock_work_init(&session->timeout_timer, prv_timeout_timer_callback);
  pbl_wallclock_work_init(&session->abandon_timer, prv_abandon_timer_callback);
  s_sync_sessions =
      (BlobDBSyncSession *)list_prepend((ListNode *)s_sync_sessions, (ListNode *)session);

  return session;
}

//! Will not return sessions for individual records
BlobDBSyncSession *blob_db_sync_get_session_for_id(BlobDBId db_id) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  BlobDBSyncSession *session = (BlobDBSyncSession *)list_find(
      (ListNode *)s_sync_sessions, prv_session_id_filter_callback, (void *)(uintptr_t)db_id);
  pbl_mutex_unlock(&s_lock);
  return session;
}

BlobDBSyncSession *blob_db_sync_get_session_for_token(uint16_t token) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  BlobDBSyncSession *session = (BlobDBSyncSession *)list_find(
      (ListNode *)s_sync_sessions, prv_session_token_filter_callback, (void *)(uintptr_t)token);
  pbl_mutex_unlock(&s_lock);
  return session;
}

static int prv_sync_db(BlobDBId db_id) {
  if (db_id >= NumBlobDBs) {
    return -EINVAL;
  }
  PBL_LOG_DBG("Starting BlobDB db sync: %d", db_id);

  if (blob_db_sync_get_session_for_id(db_id)) {
    return -EBUSY;
  }

  BlobDBDirtyItem *dirty_list = blob_db_get_dirty_list(db_id);
  if (!dirty_list) {
    blob_db_endpoint_send_sync_done(db_id);
    return 0;
  }

  BlobDBSyncSession *session = prv_create_sync_session(db_id, dirty_list, BlobDBSyncSessionTypeDB);

  prv_send_writeback(session);

  return 0;
}

int blob_db_sync_db(BlobDBId db_id) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  int rv = prv_sync_db(db_id);
  pbl_mutex_unlock(&s_lock);
  return rv;
}

static int prv_sync_record(BlobDBId db_id, const void *key, int key_len, time_t last_updated) {
  if (db_id >= NumBlobDBs) {
    return -EINVAL;
  }

  BlobDBSyncSession *session = blob_db_sync_get_session_for_id(db_id);
  if (session) {
    // This will get picked up by the current session when it is done with its dirty list
    return 0;
  }

  char buffer[key_len + 1];
  strncpy(buffer, (const char *)key, key_len);
  buffer[key_len] = '\0';
  PBL_LOG_DBG("Starting BlobDB record sync: <%s>", buffer);

  BlobDBDirtyItem *dirty_list = pbl_zalloc_check(sizeof(BlobDBDirtyItem) + key_len);
  list_init((ListNode *)dirty_list);
  dirty_list->last_updated = last_updated;
  dirty_list->key_len = key_len;
  memcpy(dirty_list->key, key, key_len);

  session = prv_create_sync_session(db_id, dirty_list, BlobDBSyncSessionTypeRecord);

  prv_send_writeback(session);

  return 0;
}

int blob_db_sync_record(BlobDBId db_id, const void *key, int key_len, time_t last_updated) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  int rv = prv_sync_record(db_id, key, key_len, last_updated);
  pbl_mutex_unlock(&s_lock);
  return rv;
}

void blob_db_sync_cancel(BlobDBSyncSession *session) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  PBL_LOG_DBG("Cancelling session %d sync", session->db_id);
  pbl_wallclock_work_stop(&session->timeout_timer);
  pbl_wallclock_work_stop(&session->abandon_timer);
  blob_db_util_free_dirty_list(session->dirty_list);
  list_remove((ListNode *)session, (ListNode **)&s_sync_sessions, nullptr);
  pbl_free(session);
  pbl_mutex_unlock(&s_lock);
}

void blob_db_sync_next(BlobDBSyncSession *session) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  PBL_LOG_DBG("blob_db_sync_next");

  // Cancel abandon timer - we got a successful response, so connection is working
  pbl_wallclock_work_stop(&session->abandon_timer);

  BlobDBDirtyItem *dirty_item = session->dirty_list;
  blob_db_mark_synced(session->db_id, dirty_item->key, dirty_item->key_len);

  // we're done with this item, we pop it off the stack
  list_remove((ListNode *)dirty_item, (ListNode **)&session->dirty_list, nullptr);
  pbl_free(dirty_item);

  if (session->dirty_list) {
    prv_send_writeback(session);
  } else {
    // Check if new records became dirty while syncing the current list
    // New records could have been added while we were syncing OR
    // the list could be incomplete because we ran out of memory
    session->dirty_list = blob_db_get_dirty_list(session->db_id);
    if (session->dirty_list) {
      prv_send_writeback(session);
    } else {
      PBL_LOG_DBG("Finished syncing db %d, session type: %d", session->db_id,
                  session->session_type);
      pbl_wallclock_work_stop(&session->timeout_timer);
      pbl_wallclock_work_stop(&session->abandon_timer);
      if (session->session_type == BlobDBSyncSessionTypeDB) {
        // Only send the sync done when syncing an entire db
        blob_db_endpoint_send_sync_done(session->db_id);
      }
      list_remove((ListNode *)session, (ListNode **)&s_sync_sessions, nullptr);
      pbl_free(session);
    }
  }

  pbl_mutex_unlock(&s_lock);
}
