/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/util/uuid.h>

#include <pebble/observers/observers.h>
#include <pebble/process_management/app_install_types.h>
#include <pebble/services/put_bytes/put_bytes.h>

/**
 * @defgroup services_app_fetch_endpoint App fetch endpoint
 * @ingroup services
 * @brief Fetches app binaries from the phone.
 *
 * The watch sends an install request for an app to the phone, which then pushes the app, worker
 * and resources over put_bytes. Progress, completion and errors are notified to
 * @ref app_fetch_observers; once all parts are received the app is added to the app cache.
 * Only one fetch can be in progress at a time. The work runs on SysWorkq.
 * @{
 */

/** @brief Outcome of an app fetch. */
typedef enum {
  /** All parts were received and the app was added to the app cache. */
  AppFetchResultSuccess,
  /** The phone did not start or continue the put_bytes transfer in time. */
  AppFetchResultTimeoutError,
  /** Unexpected message, unexpected put_bytes object or failure to update the app cache. */
  AppFetchResultGeneralFailure,
  /** The phone is busy. */
  AppFetchResultPhoneBusy,
  /** The phone does not know the requested UUID. */
  AppFetchResultUUIDInvalid,
  /** The request could not be sent to the phone. */
  AppFetchResultNoBluetooth,
  /** The put_bytes transfer failed. */
  AppFetchResultPutBytesFailure,
  /** The phone has no data for the app, e.g. no internet connection. */
  AppFetchResultNoData,
  /** The fetch was cancelled. */
  AppFetchResultUserCancelled,
  /** The app's JavaScript is incompatible. */
  AppFetchResultIncompatibleJSFailure,
} AppFetchResult;

/** @brief Result of the last app fetch. */
typedef struct {
  /** Outcome of the fetch. */
  AppFetchResult error;
  /** App that was fetched. */
  AppInstallId id;
} AppFetchError;

/** @brief Kind of app fetch notification. */
typedef enum {
  /** The fetch started. */
  AppFetchEventTypeStart,
  /** The fetch progressed, the value is the percent done. */
  AppFetchEventTypeProgress,
  /** The fetch finished successfully. */
  AppFetchEventTypeFinish,
  /** The fetch failed, the value is an @ref AppFetchResult. */
  AppFetchEventTypeError,
} AppFetchEventType;

/**
 * @brief Notified as the fetch in progress advances.
 *
 * The data packs an @ref AppFetchEventType and a value, read with app_fetch_event_type() and
 * app_fetch_event_value().
 */
OBSERVERS_DECLARE(app_fetch_observers);

/**
 * @brief Get the kind of an app fetch notification.
 *
 * @param data Notification data.
 * @return Kind of notification.
 */
static inline AppFetchEventType app_fetch_event_type(void *data) {
  return (AppFetchEventType)((uintptr_t)data & 0xff);
}

/**
 * @brief Get the value of an app fetch notification.
 *
 * @param data Notification data.
 * @return Percent done or @ref AppFetchResult, depending on the kind.
 */
static inline uint8_t app_fetch_event_value(void *data) {
  return (uint8_t)((uintptr_t)data >> 8);
}

/**
 * @brief Request the binaries of an app from the phone.
 *
 * Ignored if a fetch is already in progress.
 *
 * @param uuid UUID of the app.
 * @param app_id Install id of the app.
 * @param has_worker true if the app has a worker binary to fetch.
 */
void app_fetch_binaries(const Uuid *uuid, AppInstallId app_id, bool has_worker);

/**
 * @brief Cancel a fetch in progress.
 *
 * The cancellation runs asynchronously on SysWorkq.
 *
 * @param app_id App whose fetch is cancelled; @c INSTALL_ID_INVALID cancels any fetch.
 */
void app_fetch_cancel(AppInstallId app_id);

/**
 * @brief Cancel a fetch in progress, synchronously.
 *
 * Must be called from SysWorkq.
 *
 * @param app_id App whose fetch is cancelled; @c INSTALL_ID_INVALID cancels any fetch.
 */
void app_fetch_cancel_from_sys_work(AppInstallId app_id);

/**
 * @brief Check whether a fetch is in progress.
 *
 * @return true if a fetch is in progress.
 */
bool app_fetch_in_progress(void);

/**
 * @brief Handle a put_bytes event.
 *
 * Tracks the progress and completion of the fetched parts. Called from Main; ignored if no
 * fetch is in progress.
 *
 * @param pb_event Put bytes report, copied before processing.
 */
void app_fetch_handle_put_bytes(const struct put_bytes_report *pb_event);

/**
 * @brief Get the result of the last fetch.
 *
 * @return Result and app of the last fetch.
 */
AppFetchError app_fetch_get_previous_error(void);

/** @} */
