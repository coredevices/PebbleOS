/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/drivers/flash.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/session.h>
#include <pbl/util/list.h>
#include <pbl/util/string.h>
#include <pbl/util/uuid.h>

#include <pebble/applib/data_logging.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/data_logging/data_logging_service.h>
#include <pebble/services/data_logging/dls_endpoint.h>
#include <pebble/services/data_logging/dls_list.h>
#include <pebble/services/data_logging/dls_storage.h>
#include <pebble/services/time.h>
#include <pebble/syscalls.h>

PBL_LOG_MODULE_DEFINE(service_data_logging, CONFIG_SERVICE_DATA_LOGGING_LOG_LEVEL);

static bool s_sends_enabled_pp = true;
static bool s_sends_enabled_run_level = true;

#define DATALOGGING_DO_FLUSH_CHECK_INTERVAL_MINUTES 5

static bool prv_sends_enabled(void) {
  return (s_sends_enabled_run_level && s_sends_enabled_pp);
}

// Snapshot the session list, then chain one send per background work queue callback.
// Iterating + sending inline under s_list_mutex can stall SysWorkq for
// ~500ms per session (the pbl_pp_send_buffer_begin timeout),
// tripping the watchdog once the pool fills.
typedef struct {
  ListNode list_node;
  DataLoggingSession *session;
  Uuid app_uuid;
  time_t timestamp;
  uint32_t tag;
  bool empty;
} DataLoggingSendEntry;

typedef struct {
  DataLoggingSendEntry *head;
  bool empty;
} DataLoggingSendBuildCtx;

// Touched only on SysWorkq (the background work queue), so no synchronization needed.
static bool s_flush_in_progress = false;

static void prv_send_next_session_sys_work_cb(void *data);

static bool prv_add_send_entry_cb(DataLoggingSession *session, void *data) {
  DataLoggingSendBuildCtx *ctx = (DataLoggingSendBuildCtx *)data;
  DataLoggingSendEntry *entry = pbl_malloc(sizeof(DataLoggingSendEntry));
  if (!entry) {
    // OOM: send what we already queued; the next 5-minute tick will retry.
    PBL_LOG_WRN("OOM building DLS flush list; truncating pass");
    return false;
  }
  *entry = (DataLoggingSendEntry){
    .session = session,
    .app_uuid = session->app_uuid,
    .timestamp = session->session_created_timestamp,
    .tag = session->tag,
    .empty = ctx->empty,
  };
  ctx->head = (DataLoggingSendEntry *)list_insert_before((ListNode *)ctx->head, &entry->list_node);
  return true;
}

static void prv_drain_send_list(DataLoggingSendEntry *head) {
  while (head) {
    DataLoggingSendEntry *entry = head;
    head = (DataLoggingSendEntry *)list_pop_head((ListNode *)head);
    pbl_free(entry);
  }
}

static void prv_send_next_session_sys_work_cb(void *data) {
  DataLoggingSendEntry *entry = (DataLoggingSendEntry *)data;
  if (!entry) {
    s_flush_in_progress = false;
    return;
  }

  DataLoggingSendEntry *new_head = (DataLoggingSendEntry *)list_pop_head((ListNode *)entry);

  // The session may have been freed between snapshot and now; the identity
  // tuple guards against the pointer being reused for a different session.
  if (dls_list_is_session_valid(entry->session) &&
      uuid_equal(&entry->app_uuid, &entry->session->app_uuid) &&
      entry->timestamp == entry->session->session_created_timestamp &&
      entry->tag == entry->session->tag) {
    dls_private_send_session(entry->session, entry->empty);
  }
  pbl_free(entry);

  if (!new_head) {
    s_flush_in_progress = false;
    return;
  }

  if (!pbl_sys_work_call(prv_send_next_session_sys_work_cb, new_head)) {
    PBL_LOG_WRN("Failed to schedule next DLS flush callback; aborting pass");
    prv_drain_send_list(new_head);
    s_flush_in_progress = false;
  }
}

//! @param empty_all_data A bool that indicates if the session should be force emptied
static void prv_send_all_sessions_sys_work_cb(void *empty_all_data) {
  if (s_flush_in_progress) {
    return;
  }

  DataLoggingSendBuildCtx ctx = {
    .head = nullptr,
    .empty = (bool)(uintptr_t)empty_all_data,
  };
  dls_list_for_each_session(prv_add_send_entry_cb, &ctx);

  if (!ctx.head) {
    return;
  }

  s_flush_in_progress = true;
  prv_send_next_session_sys_work_cb(ctx.head);
}

// ----------------------------------------------------------------------------------------
static void prv_check_all_sessions_timer_cb(struct pbl_work *work) {
  // If sends are not enabled, do nothing
  if (!prv_sends_enabled()) {
    PBL_LOG_INFO("Not sending sessions because sending is disabled");
    return;
  }

  // We regularly check all our sessions to see if we have any data to send. Normally we want to
  // avoid sending the data unless there's a lot of data spooled up. This allows us to reduce the
  // number of times we have to send data for each session by batching it up into larger, fewer
  // messages. However, occasionally we do want to flush everything out.
  static int check_counter = 0;

  PBL_LOG_DBG("send all sessions: empty %s connected %s counter %u",
              bool_to_str(check_counter == 0), bool_to_str(pbl_pp_session_get_system() != nullptr),
              check_counter);

  pbl_sys_work_call(prv_send_all_sessions_sys_work_cb, (void *)(uintptr_t)(check_counter == 0));

  // force a flush every 15 minutes
  static const int EMPTY_ALL_SESSIONS_INTERVAL_MINUTES =
      15 / DATALOGGING_DO_FLUSH_CHECK_INTERVAL_MINUTES;
  check_counter = (check_counter + 1) % EMPTY_ALL_SESSIONS_INTERVAL_MINUTES;
}

// ----------------------------------------------------------------------------------------
static struct pbl_wallclock_work prv_check_all_sessions_timer_info;

// ----------------------------------------------------------------------------------------
static void prv_remove_logging_session(DataLoggingSession *data) {
  DataLoggingSession *logging_session = (DataLoggingSession *)data;

  PBL_LOG_DBG("Removing session %d.", logging_session->comm.session_id);

  dls_endpoint_close_session(logging_session->comm.session_id);
  dls_storage_delete_logging_storage(logging_session);
  dls_list_remove_session(logging_session);
}

// ----------------------------------------------------------------------------------------
// Grab the next chunk of bytes out of the session's storage and send it to the mobile
// Returns false on unexpected errors, else true
bool dls_private_send_session(DataLoggingSession *logging_session, bool empty) {
  PBL_ASSERT_TASK(PebbleTask_SysWorkq);

  // If sends are not enabled, ignore
  if (!prv_sends_enabled()) {
    PBL_LOG_INFO("Not sending session because sending is disabled");
    return true;
  }

  // Only attempt to send data out if we can communicate with the phone
  if (pbl_pp_session_get_system() == nullptr) {
    return true;
  }

  int32_t total_bytes = logging_session->storage.num_bytes;
  bool inactive = (dls_get_session_status(logging_session) == DataLoggingStatusInactive);

  PBL_LOG_DBG("de-logging session %" PRIu8 ", tag %" PRIu32 " (inactive %s tot_bytes %" PRIu32
              " empty %s)",
              logging_session->comm.session_id, logging_session->tag, bool_to_str(inactive),
              total_bytes, bool_to_str(empty));

  if (inactive && (total_bytes == 0)) {
    prv_remove_logging_session(logging_session);
    return true;
  } else if (!empty && !inactive && (total_bytes < 8000)) {
    return true; // nothing to flush yet
  }

  bool success = false;
  uint8_t *buffer = pbl_malloc_check(DLS_ENDPOINT_MAX_PAYLOAD);
  unsigned int num_bytes = DLS_ENDPOINT_MAX_PAYLOAD;
  PBL_ASSERTN(logging_session->item_size <= num_bytes);
  num_bytes -= (num_bytes % logging_session->item_size);

  uint32_t new_read_offset;
  int32_t read_bytes = dls_storage_read(logging_session, buffer, num_bytes, &new_read_offset);
  if (read_bytes < 0) {
    goto exit;
  }
  PBL_ASSERTN((uint32_t)read_bytes <= DLS_ENDPOINT_MAX_PAYLOAD);

  unsigned int leftover_bytes = read_bytes % logging_session->item_size;
  if (leftover_bytes) {
    PBL_LOG_ERR("leftover bytes in the session. Flushing...");
    // remove the number of leftover bytes so we fall back on our feet
    read_bytes -= leftover_bytes;
    dls_storage_consume(logging_session, leftover_bytes);
  }

  success = dls_endpoint_send_data(logging_session, buffer, read_bytes);

exit:
  pbl_free(buffer);
  return (success);
}

// ----------------------------------------------------------------------------------------
void dls_init(void) {
  dls_endpoint_init();
  dls_list_init();

  // rebuild data logging_sessions
  dls_storage_rebuild();

  // add callbacks to empty and check logging_sessions
  pbl_wallclock_work_init(&prv_check_all_sessions_timer_info, prv_check_all_sessions_timer_cb);
  pbl_wallclock_work_start(&pbl_sys_workq_high, &prv_check_all_sessions_timer_info, 60,
                           DATALOGGING_DO_FLUSH_CHECK_INTERVAL_MINUTES);
}

// ----------------------------------------------------------------------------------------
void dls_clear(void) {
  dls_list_remove_all();
  dls_storage_invalidate_all();
}

// ----------------------------------------------------------------------------------------
// Get the send_enable setting
bool dls_get_send_enable(void) {
  return prv_sends_enabled();
}

// ----------------------------------------------------------------------------------------
// Set the send_enable setting
void dls_set_send_enable_pp(bool setting) {
  s_sends_enabled_pp = setting;
}

// ----------------------------------------------------------------------------------------
// Set the send_enable setting
void dls_set_send_enable_run_level(bool setting) {
  s_sends_enabled_run_level = setting;
}

// ----------------------------------------------------------------------------------------
typedef struct {
  PebbleTask task;
  bool locked; //!< A session of the task is still locked
} InactivateSessionsContext;

// Callback used by dls_inactivate_sessions.
static bool prv_inactivate_sessions_each_cb(DataLoggingSession *session, void *data) {
  // Note that s_list_mutex is already owned because this is called from
  // dls_list_for_each_session(), so we CANNOT (and don't need to) call dls_lock_session() from
  // here because that could result in a deadlock (see comments in dls_lock_session).
  dls_assert_own_list_mutex();
  if (session->status != DataLoggingStatusActive) {
    // Already inactive
    return true;
  }

  InactivateSessionsContext *context = data;
  PebbleTask task = context->task;

  // System data logging sessions are responsible for killing themselves
  Uuid system_uuid = UUID_SYSTEM;
  if (!uuid_equal(&session->app_uuid, &system_uuid)) {
    if (task == session->task) {
      PBL_LOG_DBG("Inactivating session: %" PRIu8, session->comm.session_id);

      // The task itself never exits with the session locked, as all the lock/unlock session
      // calls are made from privileged mode. The other process of the app can hold the lock
      // though: a worker resumes the sessions of its app, and the other way round. The session
      // then ends with that unlock, see dls_unlock_session().
      if (session->data->open_count > 0) {
        session->data->inactivate_pending = true;
        session->data->buffer_owner_exited = true;
        context->locked = true;
        return true;
      }

      // Free the buffer if it's in kernel heap. If not in kernel heap we are intentionally not
      // freeing the data->buffer_storage because it was allocated on the client's heap, and the
      // client is being destroyed.
      if (session->data->buffer_in_kernel_heap) {
        pbl_free(session->data->buffer_storage);
      }

      session->status = DataLoggingStatusInactive;
      // Free up the data and mutex for this session
      pbl_mutex_deinit(&session->data->mutex);
      pbl_free(session->data);
      session->data = nullptr;
    }
  }

  return true;
}

// ----------------------------------------------------------------------------------------
void dls_send_all_sessions(void) {
  // If sends are not enabled, do nothing
  if (!prv_sends_enabled()) {
    PBL_LOG_INFO("Not sending sessions because sending is disabled");
    return;
  }
  pbl_sys_work_call(prv_send_all_sessions_sys_work_cb, (void *)true);
}

// ----------------------------------------------------------------------------------------
// Mark all sessions belonging to 'task' as inactive so that no more data can be added to them.
// They will only be deleted after the endpoint finishes sending the data to the mobile.
void dls_inactivate_sessions(PebbleTask task) {
  // A locked session ends with its unlock, which is at most a write to its buffer away. Wait for
  // it, as that buffer may be on the heap of the process that is going away.
  for (int tries = 0; tries < 100; tries++) {
    InactivateSessionsContext context = {.task = task};
    dls_list_for_each_session(prv_inactivate_sessions_each_cb, &context);
    if (!context.locked) {
      return;
    }
    pbl_sleep_ms(10);
  }
  PBL_LOG_ERR("Sessions of task %d still locked", task);
}

// ----------------------------------------------------------------------------------------
static DataLoggingSession *prv_dls_create(uint32_t tag, DataLoggingItemType item_type,
                                          uint16_t item_size, bool buffered, void *buffer,
                                          bool resume, const Uuid *uuid) {
  // validate size parameter
  if (item_size == 0 || (buffered && item_size > DLS_SESSION_MAX_BUFFERED_ITEM_SIZE) ||
      (!buffered && item_size > DLS_ENDPOINT_MAX_PAYLOAD)) {
    PBL_LOG_ERR("invalid logging_session item size, %d", item_size);
    return (nullptr);
  } else if (item_type == DATA_LOGGING_UINT || item_type == DATA_LOGGING_INT) {
    if (item_size > 4 || item_size == 3) {
      PBL_LOG_ERR("Invalid data width: integer types can be 1, 2, or 4 bytes");
      return (nullptr);
    }
  }

  DataLoggingSession *logging_session = dls_list_find_active_session(tag, uuid);

  if (!resume && logging_session != nullptr) {
    dls_finish(logging_session);
    logging_session = nullptr;
  }

  if (logging_session == nullptr) {
    logging_session = dls_list_create_session(tag, item_type, item_size, uuid, pbl_realtime(),
                                              DataLoggingStatusActive);
    if (logging_session == nullptr) {
      // No need to log again here, dls_list_create_session will log on our behalf
      return nullptr;
    }

    // Add to the linked list of logging_sessions. This assigns a new unique session_id to this
    // session.
    dls_list_add_new_session(logging_session);

    if (buffered) {
      uint32_t buf_size = DLS_SESSION_MIN_BUFFER_SIZE;

      // Allocate the buffer if the caller didn't
      if (!buffer) {
        // Workers are allowed to allocate the buffer storage in the system heap because
        // they have such limited memory
        PebbleTask task = pebble_task_get_current();
        PBL_ASSERTN(task == PebbleTask_Worker || task == PebbleTask_Main ||
                    task == PebbleTask_SysWorkq);
        buffer = pbl_malloc_check(buf_size);
        logging_session->data->buffer_in_kernel_heap = true;
      }
      logging_session->data->buffer_storage = buffer;
      pbl_shared_cbuf_init(&logging_session->data->buffer, logging_session->data->buffer_storage,
                           buf_size);
      pbl_shared_cbuf_add_client(&logging_session->data->buffer,
                                 &logging_session->data->buffer_client);
    } else {
      // non buffered sessions can only be created/used from SysWorkq
      PBL_ASSERT_TASK(PebbleTask_SysWorkq);
    }
  }

  // send an open message
  dls_endpoint_open_session(logging_session);

  return (logging_session);
}

// ----------------------------------------------------------------------------------------
DataLoggingSession *dls_create(uint32_t tag, DataLoggingItemType item_type, uint16_t item_size,
                               bool buffered, bool resume, const Uuid *uuid) {
  return prv_dls_create(tag, item_type, item_size, buffered, nullptr /*buffer*/, resume, uuid);
}

// ----------------------------------------------------------------------------------------
DataLoggingSession *dls_create_current_process(uint32_t tag, DataLoggingItemType item_type,
                                               uint16_t item_size, void *buffer, bool resume) {
  const PebbleProcessMd *md = sys_process_manager_get_current_process_md();
  return prv_dls_create(tag, item_type, item_size, true, buffer, resume, &md->uuid);
}

// ----------------------------------------------------------------------------------------
void dls_finish(DataLoggingSession *logging_session) {
  PBL_ASSERTN(logging_session != nullptr);
  if (uuid_is_system(&logging_session->app_uuid)) {
    PBL_LOG_WRN("Finishing the system data logging session at %p", logging_session);
  }

  bool is_active = dls_lock_session(logging_session);
  if (!is_active) {
    PBL_LOG_WRN("Tried to close a non-active data logging session");
    return;
  }

  // Wait for write buffer to empty
  int timeout = 1000; // 1 second
  while (logging_session->data->buffer_storage != nullptr && timeout) {
    int bytes_pending = pbl_shared_cbuf_get_read_space_remaining(
        &logging_session->data->buffer, &logging_session->data->buffer_client);
    if (bytes_pending == 0) {
      break;
    }

    // There's still bytes in the circular buffer that haven't been persisted to flash yet. Just
    // unlock and wait a little bit, since the background work queue should be busy writing these to
    // flash.
    dls_unlock_session(logging_session, false /*inactivate*/);
    timeout -= 10;
    pbl_sleep_ms(10);
    if (!dls_lock_session(logging_session)) {
      // Someone snuck in and marked it inactive on us
      goto exit;
    }
  }

  if (timeout <= 0) {
    PBL_LOG_ERR("Timed out waiting for logging_session to write");
  }
  dls_unlock_session(logging_session, true /*inactivate*/);
exit:
  dls_send_all_sessions();
}

// ----------------------------------------------------------------------------------------
static bool prv_write_session_to_flash(DataLoggingSession *session, void *data) {
  dls_storage_write_session(session);
  return true;
}

static void prv_write_all_sessions_to_flash(void *data) {
  dls_list_for_each_session(prv_write_session_to_flash, nullptr);
}

// ----------------------------------------------------------------------------------------
DataLoggingResult dls_log(DataLoggingSession *session, const void *data, uint32_t num_items) {
  PBL_ASSERTN(session != nullptr && data != nullptr);
  DataLoggingResult result = DATA_LOGGING_SUCCESS;

  if (num_items == 0 || data == nullptr) {
    return (DATA_LOGGING_INVALID_PARAMS);
  }

  uint32_t num_bytes = num_items * session->item_size;

  bool active = dls_lock_session(session);
  if (!active) {
    return (DATA_LOGGING_CLOSED);
  }

  if (session->data->buffer_storage && num_bytes > DLS_SESSION_MAX_BUFFERED_ITEM_SIZE) {
    result = DATA_LOGGING_INVALID_PARAMS;
    goto unlock_and_exit;
  }

  PBL_LOG_DBG("logging %d items of size %d to session %d", (int)num_items, (int)session->item_size,
              session->comm.session_id);

  if (!session->data->buffer_storage) {
    // Unbuffered, we can write to storage immediately
    if (!dls_storage_write_data(session, data, num_bytes)) {
      // We always overwrite old data, so the only possibility for failure here is an internal
      // PFS error.
      result = DATA_LOGGING_INTERNAL_ERR;
    }
    goto unlock_and_exit;
  }

  if (pbl_shared_cbuf_get_write_space_remaining(&session->data->buffer) < num_bytes) {
    result = DATA_LOGGING_BUSY;
    goto unlock_and_exit;
  }

  pbl_shared_cbuf_write(&session->data->buffer, data, num_bytes, false /*advance_slackers*/);

  // Only enqueue work on the sys_work if we're not already waiting on the background work queue to
  // handle previously enqueued work for this session.
  if (!session->data->write_request_pending) {
    session->data->write_request_pending = true;
    pbl_sys_work_call(prv_write_all_sessions_to_flash, nullptr);
  }

unlock_and_exit:
  dls_unlock_session(session, false /*inactive*/);
#ifdef DLS_DEBUG_SEND_IMMEDIATELY
  dls_send_all_sessions();
#endif
  return (result);
}

// ----------------------------------------------------------------------------------------
bool dls_is_session_valid(DataLoggingSession *logging_session) {
  return dls_list_is_session_valid(logging_session);
}

bool dls_is_session_of_current_process(DataLoggingSession *logging_session) {
  const PebbleProcessMd *md = sys_process_manager_get_current_process_md();
  return md != nullptr && uuid_equal(&logging_session->app_uuid, &md->uuid);
}

// ----------------------------------------------------------------------------------------
// These methods provided for unit tests
int dls_test_read(DataLoggingSession *logging_session, uint8_t *buffer, int num_bytes) {
  uint32_t new_read_offset;
  return (dls_storage_read(logging_session, buffer, num_bytes, &new_read_offset));
}

int dls_test_consume(DataLoggingSession *logging_session, int num_bytes) {
  dls_storage_consume(logging_session, num_bytes);

  return (num_bytes);
}

int dls_test_get_num_bytes(DataLoggingSession *logging_session) {
  return (logging_session->storage.num_bytes);
}

int dls_test_get_tag(DataLoggingSession *logging_session) {
  return (logging_session->tag);
}

uint8_t dls_test_get_session_id(DataLoggingSession *logging_session) {
  return (logging_session->comm.session_id);
}
