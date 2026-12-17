/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/syscall.h>
#include <pbl/pp/session.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/app_session.h>

PBL_SYSCALL(struct pbl_pp_session *, sys_app_pp_get_comm_session) {
  struct pbl_pp_session *app_session = nullptr;
  app_session_sanitize(&app_session);
  return app_session;
}

PBL_SYSCALL(bool, sys_app_pp_send_data, (VAL, struct pbl_pp_session *, session),
            (VAL, uint16_t, endpoint_id), (IN_BUF, const uint8_t *, data, length),
            (VAL, uint16_t, length)) {
  if (from_user && pebble_task_get_current() != PebbleTask_App) {
    pbl_syscall_fail();
  }
  if (!app_session_is_endpoint_allowed(endpoint_id)) {
    pbl_syscall_fail();
  }
  return app_session_send(session, endpoint_id, data, length) == 0;
}

PBL_SYSCALL(bool, sys_app_pp_has_capability, (VAL, enum pbl_pp_capability, capability)) {
  return app_session_has_capability(capability);
}

PBL_SYSCALL(bool, sys_system_pp_has_capability, (VAL, enum pbl_pp_capability, capability)) {
  return pbl_pp_session_has_capability(pbl_pp_session_get_system(), capability);
}
