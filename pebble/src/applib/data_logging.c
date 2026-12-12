/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <applib/applib_malloc.auto.h>
#include <pebble/applib/app_logging.h>
#include <pebble/applib/data_logging.h>
#include <pebble/services/data_logging/dls_private.h>
#include <pebble/syscall/syscall.h>

DataLoggingSessionRef data_logging_create(uint32_t tag, DataLoggingItemType item_type,
                                          uint16_t item_length, bool resume) {
  void *buffer = nullptr;

  // For workers, dls_create_current_process() will create the buffer for us. All others must
  // allocate the buffer in their own heap (before going into privileged mode).
  if (pebble_task_get_current() != PebbleTask_Worker) {
    buffer = applib_malloc(DLS_SESSION_MIN_BUFFER_SIZE);
    if (!buffer) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "insufficient memory");
      return nullptr;
    }
  }

  // Create the session
  DataLoggingSessionRef session =
      sys_data_logging_create(tag, item_type, item_length, buffer, resume);
  if (session == nullptr && buffer != nullptr) {
    applib_free(buffer);
  }

  return session;
}

void data_logging_finish(DataLoggingSessionRef logging_session) {
  sys_data_logging_finish(logging_session);
}

DataLoggingResult data_logging_log(DataLoggingSessionRef logging_session, const void *data,
                                   uint32_t num_items) {
  return sys_data_logging_log(logging_session, data, num_items);
}
