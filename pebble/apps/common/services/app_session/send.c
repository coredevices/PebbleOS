/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/bluetooth/responsiveness.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>

#include <pebble/applib/app_message/app_message_internal.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/app_session.h>

#define SEND_FAST_LINK_TIMEOUT_S 10

static struct pbl_bt_responsiveness_req s_send_response_time_req;

bool app_session_is_endpoint_allowed(uint16_t endpoint_id) {
  return (endpoint_id == APP_MESSAGE_ENDPOINT_ID);
}

int app_session_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                     size_t length) {
  app_session_sanitize(&session);
  if (!session) {
    // No session connected that can serve the currently running app
    return -ENOTCONN;
  }

  const AppInstallId app_id = app_manager_get_current_app_id();
  app_install_mark_prioritized(app_id, true /* can_expire */);

  // TODO: use a heuristic to decide whether to put the connection in fast mode
  pbl_pp_session_set_responsiveness(session, &s_send_response_time_req, PBL_BT_RESPONSE_TIME_MIN,
                                    SEND_FAST_LINK_TIMEOUT_S);

  // FIXME: Let the app task wait indefinitely for now
  const uint32_t timeout_ms = ~0;
  return pbl_pp_send(session, endpoint_id, data, length, timeout_ms);
}
