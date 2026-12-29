/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdlib.h>

#include <pbl/drivers/flash.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/uuid.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/data_logging/dls_list.h>

PBL_LOG_MODULE_DECLARE(service_data_logging, CONFIG_SERVICE_DATA_LOGGING_LOG_LEVEL);

static DataLoggingSession *s_logging_sessions;
static PBL_MUTEX_DEFINE(s_list_mutex);

// ---------------------------------------------------------------------------------------
// Assert that the current task owns the list mutex
void dls_assert_own_list_mutex(void) {
  PBL_ASSERTN(pbl_mutex_is_owner(&s_list_mutex));
}

// ---------------------------------------------------------------------------------------
// Lock a session (if active). If session was active, locks it and returns true.
// If session is not active, does no locking and returns false.
//
// Note regarding the list_mutex and the session->data-mutex:
//   * session->status can only be read/modified while holding the list mutex
//   * session->data->open_count can only be read/modified while holding the list mutex
//     and is only available if session->status == DataLoggingStatusActive
//   * In order to avoid deadlocks,
//      - s_list_mutex MUST be released before trying to grab session->data->mutex.
//      - session->data->open_count must incremented to be > 0 under s_list_mutex before you can
//        grab session->data-mutex
//      - if you already own session->data-mutex, it is OK to grab s_list_mutex
bool dls_lock_session(DataLoggingSession *session) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  // A session that is only waiting for its last unlock to end is no longer anybody's to use
  if (session->status != DataLoggingStatusActive || session->data->inactivate_pending) {
    pbl_mutex_unlock(&s_list_mutex);
    return false;
  }

  PBL_ASSERTN(session->data);

  // Incrementing open_count insures that no one else can do a dls_unlock_session(inactivate=true)
  // on it and cause it to be freed before we grab the session->data->mutex below.
  session->data->open_count++;
  pbl_mutex_unlock(&s_list_mutex);

  pbl_mutex_lock(&session->data->mutex, PBL_FOREVER);

  // It may have ended while we waited for the lock
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  const bool ended = session->data->inactivate_pending;
  pbl_mutex_unlock(&s_list_mutex);
  if (ended) {
    dls_unlock_session(session, false /*inactivate*/);
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------------------
// Callback used to free a storage buffer from unprivileged mode.
static void prv_free_storage_buffer_cb(void *p) {
  PBL_LOG_DBG("Freeing buffer storage ptr: %p", p);
  applib_free(p);
}

// ---------------------------------------------------------------------------------------
static void prv_free_storage_buffer(DataLoggingSession *session) {
  if (!session->data->buffer_storage) {
    // Skip if no buffer to free.
    return;
  }

  if (session->data->buffer_in_kernel_heap) {
    pbl_free(session->data->buffer_storage);
  } else if (session->data->buffer_owner_exited) {
    // Went with the heap of its process
  } else {
    // The subscriber's buffer was allocated on its unprivileged process heap (app or worker). It
    // is unsafe to free it from here in privileged mode because a corrupted heap could crash the
    // watch. We will post a callback event to the process's event handler which is executed
    // in unprivileged mode.
    process_manager_call(pebble_task_get_current(), prv_free_storage_buffer_cb,
                         session->data->buffer_storage);
  }
}

// ---------------------------------------------------------------------------------------
// Unlock a session previous locked by dls_lock_session(). If inactive is true, this also marks
// the session inactive and frees the memory used for maintaining the active state. See the
// comments above in dls_lock_session() for a description of the locking strategy.
void dls_unlock_session(DataLoggingSession *session, bool inactivate) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);

  PBL_ASSERTN(session->data->open_count > 0);
  if (inactivate) {
    session->data->inactivate_pending = true;
  }
  session->data->open_count--;
  if (session->data->inactivate_pending && session->data->open_count == 0) {
    session->status = DataLoggingStatusInactive;
    pbl_mutex_unlock(&s_list_mutex);

    prv_free_storage_buffer(session);
    pbl_mutex_unlock(&session->data->mutex);
    pbl_mutex_deinit(&session->data->mutex);
    pbl_free(session->data);
    session->data = nullptr;

  } else {
    pbl_mutex_unlock(&s_list_mutex);
    pbl_mutex_unlock(&session->data->mutex);
  }
}

// ---------------------------------------------------------------------------------------
// Return session status
DataLoggingStatus dls_get_session_status(DataLoggingSession *session) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  DataLoggingStatus status = session->status;
  pbl_mutex_unlock(&s_list_mutex);
  return status;
}

DataLoggingSession *dls_list_find_by_session_id(uint8_t session_id) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  DataLoggingSession *iter = s_logging_sessions;
  while (iter != nullptr) {
    if (iter->comm.session_id > session_id) {
      break;
    }
    if (iter->comm.session_id == session_id) {
      pbl_mutex_unlock(&s_list_mutex);
      return (iter);
    }
    iter = iter->next;
  }

  pbl_mutex_unlock(&s_list_mutex);
  return (nullptr);
}

DataLoggingSession *dls_list_find_active_session(uint32_t tag, const Uuid *app_uuid) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  DataLoggingSession *iter = s_logging_sessions;
  while (iter != nullptr) {
    if (iter->tag == tag && uuid_equal(&(iter->app_uuid), app_uuid) &&
        iter->status == DataLoggingStatusActive) {
      pbl_mutex_unlock(&s_list_mutex);
      return (iter);
    }
    iter = iter->next;
  }

  pbl_mutex_unlock(&s_list_mutex);
  return (nullptr);
}

void dls_list_remove_session(DataLoggingSession *logging_session) {
  if (uuid_is_system(&logging_session->app_uuid)) {
    PBL_LOG_WRN("Deleting the system data logging session with tag %" PRIu32, logging_session->tag);
  }

  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  DataLoggingSession **iter = &s_logging_sessions;

  while (*iter != nullptr) {
    if (*iter == logging_session) {
      *iter = (*iter)->next;
      pbl_mutex_unlock(&s_list_mutex);
      if (logging_session->data) {
        pbl_mutex_deinit(&logging_session->data->mutex);
        pbl_free(logging_session->data);
      }
      pbl_free(logging_session);
      return;
    }
    iter = &((*iter)->next);
  }

  pbl_mutex_unlock(&s_list_mutex);
}

void dls_list_remove_all(void) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  DataLoggingSession *cur = s_logging_sessions;
  DataLoggingSession *next;
  while (cur != nullptr) {
    next = cur->next;
    if (cur->data) {
      pbl_mutex_deinit(&cur->data->mutex);
      pbl_free(cur->data);
    }
    pbl_free(cur);
    cur = next;
  }

  s_logging_sessions = nullptr;
  pbl_mutex_unlock(&s_list_mutex);
}

//! Insert logging session with known id
void dls_list_insert_session(DataLoggingSession *logging_session) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  DataLoggingSession **iter = &s_logging_sessions;

  for (int i = 0; i < logging_session->comm.session_id; i++) {
    if (*iter == nullptr) {
      break;
    }
    PBL_ASSERTN(logging_session->comm.session_id != (*iter)->comm.session_id);
    if ((*iter)->comm.session_id > logging_session->comm.session_id) {
      break;
    }
    iter = &((*iter)->next);
  }

  logging_session->next = *iter;
  *iter = logging_session;

  PBL_LOG_DBG("Created session: %p id %" PRIu8 " tag %" PRIu32, logging_session,
              logging_session->comm.session_id, logging_session->tag);

  pbl_mutex_unlock(&s_list_mutex);
}

// The newlib headers do not expose this because of the __STRICT_ANSI__ define
extern int rand_r(unsigned *seed);

uint8_t dls_list_add_new_session(DataLoggingSession *logging_session) {
  // generate random ID
  int loops = 0;
  uint8_t session_id;
  unsigned seed = pbl_realtime() ^ (uintptr_t)&session_id;
  do {
    // use a custom seed to avoid apps maliciously setting the task-global seed
    session_id = rand_r(&seed) % 255;
    // FIXME better way to avoid infinite loop? or tune this
    loops++;
    PBL_ASSERTN(loops < 100);
  } while (dls_list_find_by_session_id(session_id));
  logging_session->comm.session_id = session_id;

  // insert in the spool list
  dls_list_insert_session(logging_session);

  return (session_id);
}

static bool count_session_cb(DataLoggingSession *session, void *data) {
  uint32_t *counter = (uint32_t *)data;
  ++(*counter);
  return true;
}

static uint32_t prv_get_num_sessions(void) {
  uint32_t counter = 0;
  dls_list_for_each_session(count_session_cb, &counter);
  return counter;
}

DataLoggingSession *dls_list_create_session(uint32_t tag, DataLoggingItemType type, uint16_t size,
                                            const Uuid *app_uuid, time_t timestamp,
                                            DataLoggingStatus status) {
  uint32_t num_sessions = prv_get_num_sessions();
  if (num_sessions >= DLS_MAX_NUM_SESSIONS) {
    PBL_LOG_WRN("Could not allocate additional DataLoggingSession objects");
    return nullptr;
  }

  DataLoggingSession *logging_session = pbl_malloc_check(sizeof(DataLoggingSession));

  *logging_session = (DataLoggingSession){
    .status = status,
    .app_uuid = *app_uuid,
    .tag = tag,
    .task = pebble_task_get_current(),
    .item_type = type,
    .item_size = size,
    .session_created_timestamp = timestamp,
  };

  if (status == DataLoggingStatusActive) {
    DataLoggingActiveState *active_state = pbl_malloc_check(sizeof(DataLoggingActiveState));
    *active_state = (DataLoggingActiveState){};
    pbl_mutex_init(&active_state->mutex);
    logging_session->data = active_state;
  }

  return (logging_session);
}

DataLoggingSession *dls_list_get_next(DataLoggingSession *cur) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  if (cur == nullptr) {
    // Return the head
    pbl_mutex_unlock(&s_list_mutex);
    return s_logging_sessions;
  }

  DataLoggingSession *logging_session = ((DataLoggingSession *)cur)->next;
  pbl_mutex_unlock(&s_list_mutex);
  return logging_session;
}

void dls_list_lock(void) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
}

void dls_list_unlock(void) {
  pbl_mutex_unlock(&s_list_mutex);
}

bool dls_list_for_each_session(bool(callback(DataLoggingSession *, void *)), void *data) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  DataLoggingSession *logging_session = s_logging_sessions;

  while (logging_session != nullptr) {
    // Read the next pointer first, just in case the callback ends up removing the session.
    DataLoggingSession *next_logging_session = logging_session->next;

    if (!callback(logging_session, data)) {
      pbl_mutex_unlock(&s_list_mutex);
      return false;
    }

    logging_session = next_logging_session;
  }
  pbl_mutex_unlock(&s_list_mutex);
  return true;
}

void dls_list_init(void) {
  s_logging_sessions = nullptr;
}

bool dls_list_is_session_valid(DataLoggingSession *logging_session) {
  pbl_mutex_lock(&s_list_mutex, PBL_FOREVER);
  DataLoggingSession *iter = s_logging_sessions;

  while (iter != nullptr) {
    if (iter == logging_session) {
      pbl_mutex_unlock(&s_list_mutex);
      return true;
    }
    iter = iter->next;
  }
  pbl_mutex_unlock(&s_list_mutex);

  return false;
}
