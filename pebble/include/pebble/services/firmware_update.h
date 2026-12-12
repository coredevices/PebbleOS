/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/services/put_bytes/put_bytes.h>

/**
 * @defgroup services_firmware_update Firmware update
 * @ingroup services
 * @brief Tracks a firmware update pushed by the phone.
 *
 * A firmware update start system message switches to the firmware update runlevel, launches the
 * progress UI and waits for the phone to send the firmware over put_bytes. The update is refused
 * when the battery is critically low. Progress is tracked from put_bytes events; on failure the
 * normal runlevel is restored, on success the watch reboots into the new firmware.
 * @{
 */

/** @brief Initialize the firmware update service. */
void firmware_update_init(void);

/**
 * @brief Get the progress of the running update.
 *
 * @return Percentage of the update transferred, 0 if no update is running.
 */
unsigned int firmware_update_get_percent_progress(void);

/** @brief Firmware update system message. */
enum firmware_update_msg_type {
  FIRMWARE_UPDATE_MSG_START_LEGACY,
  FIRMWARE_UPDATE_MSG_START,
  FIRMWARE_UPDATE_MSG_COMPLETE,
  FIRMWARE_UPDATE_MSG_FAILED,
};

/** @brief Firmware update system message and its progress. */
struct firmware_update_msg {
  enum firmware_update_msg_type type;
  uint32_t bytes_transferred;
  uint32_t total_transfer_size;
};

/**
 * @brief Handle a firmware update start, failure or completion system message, on Main.
 *
 * Replies to the start message with the resulting @ref FirmwareUpdateStatus.
 *
 * @param msg Message, copied.
 */
void firmware_update_handle_message(const struct firmware_update_msg *msg);

/**
 * @brief Handle a put_bytes event during an update.
 *
 * Ignored if no update is running.
 *
 * @param event Put bytes report.
 */
void firmware_update_handle_put_bytes(const struct put_bytes_report *event);

/** @brief State of the firmware update, also sent to the phone in the start response. */
typedef enum {
  /** No update running, or the last one completed. */
  FirmwareUpdateStopped = 0,
  /** An update is running. */
  FirmwareUpdateRunning = 1,
  /** The update was refused because the battery is critically low. */
  FirmwareUpdateCancelled = 2,
  /** The last update failed. */
  FirmwareUpdateFailed = 3,
} FirmwareUpdateStatus;

/**
 * @brief Get the state of the firmware update.
 *
 * @return Current state.
 */
FirmwareUpdateStatus firmware_update_current_status(void);

/**
 * @brief Check whether a firmware update is running.
 *
 * @return true if an update is running.
 */
bool firmware_update_is_in_progress(void);

/** @} */
