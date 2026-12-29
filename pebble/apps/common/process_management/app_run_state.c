/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "launcher_app_message.h"

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>

#include <pebble/core/event_loop.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/app_run_state.h>
#include <pebble/process_management/process_manager.h>

typedef struct PBL_PACKED {
  AppState state : 8;
  Uuid uuid;
} AppRunState;

static void prv_send_response(void *data) {
  AppRunState *app_run_state = (AppRunState *)data;

  struct pbl_pp_session *session = pbl_pp_session_get_system();
  if (session) {
    if (pbl_pp_session_has_capability(session, PBL_PP_CAP_RUN_STATE)) {
      char uuid_buffer[UUID_STRING_BUFFER_LENGTH];
      bool success = pbl_pp_send(session, PBL_PP_ENDPOINT_APP_RUN_STATE, (uint8_t *)app_run_state,
                                 sizeof(*app_run_state), PBL_PP_DEFAULT_TIMEOUT_MS);

      uuid_to_string(&app_run_state->uuid, uuid_buffer);
      PBL_LOG_DBG("AppRunState(0x34) %s sending status: %s - %u", (success ? "success" : "failed"),
                  uuid_buffer, app_run_state->state);
    } else {
      PBL_LOG_DBG("Using deprecated launcher_app_message");
      const bool is_running = ((app_run_state->state == RUNNING) ? true : false);
      launcher_app_message_send_app_state_deprecated(&app_run_state->uuid, is_running);
    }
  }

  pbl_free(app_run_state);
}

void app_run_state_command(struct pbl_pp_session *session, AppRunStateCommand cmd,
                           const Uuid *uuid) {
  const AppInstallId install_id = app_install_get_id_for_uuid(uuid);

  // Log most recent communication timestamp:
  app_install_mark_prioritized(install_id, true /* can_expire */);

  if (install_id == INSTALL_ID_INVALID && cmd != APP_RUN_STATE_STATUS_COMMAND) {
    char uuid_buffer[UUID_STRING_BUFFER_LENGTH];
    uuid_to_string(uuid, uuid_buffer);
    PBL_LOG_DBG("No app found with uuid %s", uuid_buffer);
    return;
  }

  switch (cmd) {
    case APP_RUN_STATE_RUN_COMMAND:
      // Launch the application provided it isn't running, otherwise this is a noop
      app_manager_put_launch_app_event(&(AppLaunchEventConfig){
        .id = install_id,
        .common.reason = APP_LAUNCH_PHONE,
      });
      break;
    case APP_RUN_STATE_STOP_COMMAND:
      // Stop the application provided it is running, otherwise this is a noop
      app_install_unmark_prioritized(install_id);
      if (app_install_is_app_running(install_id)) {
        process_manager_put_kill_process_event(PebbleTask_App, true);
      }
      break;
    case APP_RUN_STATE_STATUS_COMMAND: {
      // Determine the running application
      Uuid running_uuid;
      if (!process_manager_get_uuid(PebbleTask_App, &running_uuid)) {
        break;
      }
      uuid = &running_uuid;
      if (session != nullptr) {
        // We check the session here as to be backwards compatible with the 0x31 endpoint and
        // to avoid repeating code, the endpoint makes use of this function, but since it does
        // not have an active session (it's session is NULL), it will fall to the else case.
        AppRunState *app_run_state = pbl_malloc_check(sizeof(AppRunState));
        app_run_state->state = RUNNING;
        app_run_state->uuid = *uuid;
        prv_send_response(app_run_state);
      } else {
        launcher_app_message_send_app_state_deprecated(uuid, RUNNING);
      }
      break;
    }
    default:
      PBL_LOG_ERR("Unknown command: %d", cmd);
  }
}

void app_run_state_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                         size_t length) {
  typedef struct PBL_PACKED {
    uint8_t command;
    Uuid uuid;
  } AppStateMessage;

  const AppStateMessage *msg = (const AppStateMessage *)data;

  // The status command needs no UUID
  const bool has_uuid = (length >= sizeof(AppStateMessage));
  if (!has_uuid && msg->command != APP_RUN_STATE_STATUS_COMMAND) {
    PBL_LOG_ERR("length mismatch, expected %" PRIu32 " byte(s), got %" PRIu32 " bytes",
                (uint32_t)sizeof(AppStateMessage), (uint32_t)length);
    return;
  }
  app_run_state_command(session, msg->command,
                        (!has_uuid || uuid_is_invalid(&msg->uuid)) ? nullptr : &msg->uuid);
}

#ifdef CONFIG_SERVICE_APP_MESSAGE
PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_APP_RUN_STATE, app_run_state_protocol_msg_callback);
#endif

void app_run_state_send_update(const Uuid *uuid, AppState app_state) {
#ifndef CONFIG_SERVICE_APP_MESSAGE
  return;
#endif

  // This function deprecates the 0x31 launcher_app_message_send_app_state
  // providing a different method of interacting with the endpoint.  Calls the old
  // method if the mobile application does not support the new endpoint.

  struct pbl_pp_session *session = pbl_pp_session_get_system();
  if (!session) {
    // If we don't have a comm session open, don't bother sending application messages
    return;
  }

  // Offload to SysWorkq, because this function is called 2x when switching apps and we want to
  // be sure not to block Main for 2x 4000ms when the send buffer is full.
  AppRunState *app_run_state = pbl_malloc(sizeof(AppRunState));
  app_run_state->uuid = *uuid;
  app_run_state->state = app_state;
  pbl_sys_work_call(prv_send_response, app_run_state);
}
