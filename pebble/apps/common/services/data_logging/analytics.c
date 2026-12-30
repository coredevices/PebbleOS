/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/analytics/storage.h>
#include <pbl/util/uuid.h>

#include <pebble/services/data_logging/data_logging_service.h>

static DataLoggingSession *s_session;

static int prv_init(size_t len) {
  Uuid system_uuid = UUID_SYSTEM;

  s_session = dls_create(DlsSystemTagAnalyticsNativeHeartbeat, DATA_LOGGING_BYTE_ARRAY, len, false,
                         false, &system_uuid);
  if (s_session == nullptr) {
    return -ENOMEM;
  }

  return 0;
}

static int prv_store(const void *record, size_t len) {
  if (s_session == nullptr) {
    return -ENODEV;
  }

  if (dls_log(s_session, record, 1) != DATA_LOGGING_SUCCESS) {
    return -EIO;
  }

  return 0;
}

PBL_ANALYTICS_STORAGE_DEFINE(data_logging, prv_init, prv_store);
