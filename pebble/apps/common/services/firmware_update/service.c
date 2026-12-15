/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/sem.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>

#include <pebble/apps/core/progress_ui.h>
#include <pebble/core/event_loop.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/battery/battery_monitor.h>
#include <pebble/services/firmware_update.h>
#include <pebble/services/runlevel.h>
#include <pebble/services/system_message.h>
#include <pebble/system/panic.h>
#include <pebble/ui/modals/modal_manager.h>

PBL_LOG_MODULE_DEFINE(service_firmware_update, CONFIG_SERVICE_FIRMWARE_UPDATE_LOG_LEVEL);

// The legacy firmware UI breaks firmware and resources into 50% chunks. In reality since these
// parts are not of equal sizes, one of these '50%' blocks will take longer than the
// other. Additionally, iOS/Android and the watch are not in sync over what this should look like.
//
// The new UI allows the phone to give us more info up front about how much data will be
// transmitted and also cleanly drive a re-start of the UI to a non-0 percentage if the FW update
// is being resumed. Newer implementations should use it.

static PBL_SEM_DEFINE(s_firmware_update_semaphore, 1, 1);
static bool s_is_recovery_fw = false;
static FirmwareUpdateStatus s_update_status = FirmwareUpdateStopped;

typedef struct LegacyFwUpdateCompletionStatus {
  uint32_t recovery_percent_completion;
  uint32_t resource_percent_completion;
  uint32_t firmware_percent_completion;
} LegacyFwUpdateCompletionStatus;

typedef struct FwUpdateCompletionStatus {
  uint32_t bytes_transferred;
  uint32_t total_size;
} FwUpdateCompletionStatus;

typedef struct {
  bool use_legacy_mode;
  union {
    FwUpdateCompletionStatus status;
    LegacyFwUpdateCompletionStatus legacy_status;
  };
} FwUpdateCurrentCompletionStatus;

static FwUpdateCurrentCompletionStatus s_current_completion_status = {};

//
// Start handlers for legacy percentage status handling. Someday, we can hopefully
// remove them outright and it should just involve deleting these routines
//

static bool prv_legacy_firmware_update_get_percent_progress(uint32_t *progress) {
  if (!s_current_completion_status.use_legacy_mode) {
    return false;
  }

  LegacyFwUpdateCompletionStatus *status = &s_current_completion_status.legacy_status;
  if (s_is_recovery_fw) {
    *progress = PBL_MIN(100, status->recovery_percent_completion);
  } else {
    *progress = PBL_MIN(
        100, (status->resource_percent_completion + status->firmware_percent_completion) / 2);
  }

  return true;
}

static bool prv_legacy_handle_progress(const struct put_bytes_report *event) {
  if (!s_current_completion_status.use_legacy_mode) {
    return false;
  }

  LegacyFwUpdateCompletionStatus *status = &s_current_completion_status.legacy_status;
  switch (event->object_type) {
    case ObjectFirmware:
      status->firmware_percent_completion = event->progress_percent;
      break;

    case ObjectSysResources:
      status->resource_percent_completion = event->progress_percent;
      break;

    case ObjectRecovery:
      status->recovery_percent_completion = event->progress_percent;
      break;

    default:
      PBL_LOG_ERR("Unexpected Object type %u", event->object_type);
      break;
  }

  return true;
}

static bool prv_legacy_completion_status_init(const struct firmware_update_msg *event) {
  if (event->type != FIRMWARE_UPDATE_MSG_START_LEGACY) {
    return false;
  }

  s_current_completion_status.use_legacy_mode = true;
  LegacyFwUpdateCompletionStatus *status = &s_current_completion_status.legacy_status;

  *status = (LegacyFwUpdateCompletionStatus){
    .recovery_percent_completion = 0,
    .resource_percent_completion = 0,
    .firmware_percent_completion = 0
  };

  return true;
}

// End Legacy completion handlers

bool firmware_update_is_in_progress(void) {
  return s_update_status == FirmwareUpdateRunning;
}

FirmwareUpdateStatus firmware_update_current_status(void) {
  return s_update_status;
}

void firmware_update_init(void) {
}

static void prv_initialize_completion_status(const struct firmware_update_msg *event) {
  if (prv_legacy_completion_status_init(event)) {
    return;
  }

  s_current_completion_status.use_legacy_mode = false;
  FwUpdateCompletionStatus *status = &s_current_completion_status.status;
  *status = (FwUpdateCompletionStatus){
    .bytes_transferred = event->bytes_transferred,
    .total_size = event->total_transfer_size
  };
}

// Initialization for a firmware update could involve an erase of 8 flash
// sectors. Worst case timing for an erase is ~5s, so let's set our timeout to
// 40s to give us some headroom.
#define FIRMWARE_TIMEOUT_MS (1000 * 40)

static FirmwareUpdateStatus prv_firmware_update_start(const struct firmware_update_msg *event) {
  if (battery_monitor_critical_lockout()) {
    return FirmwareUpdateCancelled; // Disable firmware updates on low power
  }

  if ((pbl_sem_take(&s_firmware_update_semaphore, PBL_NO_WAIT) != 0)) {
    return FirmwareUpdateStopped;
  }

  FirmwareUpdateStatus result = s_update_status;
  if (result != FirmwareUpdateRunning) {
    prv_initialize_completion_status(event);

    services_set_runlevel(RunLevel_FirmwareUpdate);
    modal_manager_pop_all();

    static const ProgressUIAppArgs s_update_args = {
      .progress_source = PROGRESS_UI_SOURCE_FW_UPDATE,
    };
    app_manager_launch_new_app(&(AppLaunchConfig){
      .md = progress_ui_app_get_info(),
      .common.args = &s_update_args,
      .restart = true,
    });
    put_bytes_expect_init(FIRMWARE_TIMEOUT_MS);
    result = FirmwareUpdateRunning;
  }

  pbl_sem_give(&s_firmware_update_semaphore);
  return result;
}

static void prv_handle_firmware_update_start_msg(const struct firmware_update_msg *event) {
  FirmwareUpdateStatus result = prv_firmware_update_start(event);
  s_update_status = result;
  PBL_ASSERTN((result == FirmwareUpdateRunning) || (result == FirmwareUpdateStopped) ||
              (result == FirmwareUpdateCancelled));
  system_message_send_firmware_start_response(result);
}

static void prv_firmware_update_finish(bool failed) {
  if ((pbl_sem_take(&s_firmware_update_semaphore, PBL_NO_WAIT) != 0)) {
    return;
  }

  if (failed) {
    // If we failed, we can set it back to normal. If we succeeded, we'll reboot shortly.
    // We don't know the runlevel that was set before, so we assume it was Normal.
    services_set_runlevel(RunLevel_Normal);
  }

  s_update_status = failed ? FirmwareUpdateFailed : FirmwareUpdateStopped;

  pbl_sem_give(&s_firmware_update_semaphore);
}

unsigned int firmware_update_get_percent_progress(void) {
  if (!firmware_update_is_in_progress()) {
    return 0;
  }

  uint32_t progress = 0;
  if (prv_legacy_firmware_update_get_percent_progress(&progress)) {
    return progress;
  }

  FwUpdateCompletionStatus *status = &s_current_completion_status.status;
  if (status->total_size == 0) {
    return 0;
  }
  return (status->bytes_transferred * 100) / status->total_size;
}

static void prv_handle_message(void *data) {
  const struct firmware_update_msg *event = data;

  if (launcher_panic_get_current_error()) {
    return;
  }

  switch (event->type) {
    case FIRMWARE_UPDATE_MSG_START_LEGACY:
    case FIRMWARE_UPDATE_MSG_START:
      prv_handle_firmware_update_start_msg(event);
      break;

    case FIRMWARE_UPDATE_MSG_FAILED:
      prv_firmware_update_finish(true /* failed */);
      break;

    case FIRMWARE_UPDATE_MSG_COMPLETE:
      prv_firmware_update_finish(false /* failed */);
      break;

    default:
      break;
  }
}

void firmware_update_handle_message(const struct firmware_update_msg *msg) {
  main_work_call_copy(prv_handle_message, msg, sizeof(*msg));
}

static void prv_handle_progress(const struct put_bytes_report *event) {
  if (prv_legacy_handle_progress(event)) {
    return;
  }

  if (event->type != PUT_BYTES_REPORT_PROGRESS) {
    return; // Only progress events report bytes_transferred updates
  }

  FwUpdateCompletionStatus *status = &s_current_completion_status.status;
  status->bytes_transferred += event->bytes_transferred;
}

void firmware_update_handle_put_bytes(const struct put_bytes_report *event) {
  if (!firmware_update_is_in_progress()) {
    return; // not my pb transfer
  }

  switch (event->type) {
    case PUT_BYTES_REPORT_START:
      s_is_recovery_fw = (event->object_type == ObjectRecovery);
      prv_handle_progress(event);
      break;

    case PUT_BYTES_REPORT_PROGRESS:
      prv_handle_progress(event);
      break;

    case PUT_BYTES_REPORT_CLEANUP:
      if (event->failed) {
        // exit now in case the phone is gone
        prv_firmware_update_finish(true /* failed */);
      }
      break;

    case PUT_BYTES_REPORT_INIT_TIMEOUT:
      PBL_LOG_WRN("Timed out waiting for putbytes request from phone");
      prv_firmware_update_finish(true /* failed */);
      break;

    default:
      break;
  }
}
