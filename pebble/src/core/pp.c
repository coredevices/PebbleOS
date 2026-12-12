/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/pp/main.h>
#include <pbl/pp/session.h>
#include <pbl/pp/transports/console.h>

#include <pebble/core/comm_session.h>
#include <pebble/core/event_loop.h>
#include <pebble/observers/observers.h>
#if defined(CONFIG_PP_TRANSPORT_CONSOLE)
#include <pebble/services/bluetooth/link.h>
#endif

void pbl_pp_main_call(void (*fn)(void *data), void *data) {
  main_work_call(fn, data);
}

bool pbl_pp_main_is_current(void) {
  return launcher_task_is_current_task();
}

OBSERVERS_DEFINE(comm_session_observers);
OBSERVERS_DEFINE(remote_app_info_observers);

static void prv_put_session_event(bool is_open, bool is_system) {
  const PebbleCommSessionEvent event = {
    .is_open = is_open,
    .is_system = is_system,
  };

  observers_notify(&comm_session_observers, comm_session_event_pack(event));
}

static void prv_put_session_events(struct pbl_pp_session *session, bool is_open) {
  enum pbl_pp_destination destination;

  if (pbl_pp_session_get_destination(session, &destination) != 0) {
    return;
  }

  prv_put_session_event(is_open, true);
  if (destination == PBL_PP_DESTINATION_HYBRID) {
    prv_put_session_event(is_open, false);
  }
}

#if defined(CONFIG_PP_TRANSPORT_CONSOLE)
// A console session stands for the connection of a phone.
static void prv_put_connection_event(struct pbl_pp_session *session, bool connected) {
  if (pbl_pp_session_get_transport(session) == &pbl_pp_console_transport) {
    observers_notify(&bt_connection_observers, (void *)(uintptr_t)connected);
  }
}
#endif

static void prv_put_remote_info_event(struct pbl_pp_session *session) {
  observers_notify(&remote_app_info_observers,
                   (void *)(uintptr_t)pbl_pp_session_get_remote_os(session));
}

static void prv_session_cb(struct pbl_pp_session *session, enum pbl_pp_session_event event,
                           void *user_data) {
  switch (event) {
    case PBL_PP_SESSION_OPENED:
      prv_put_session_events(session, true);
#if defined(CONFIG_PP_TRANSPORT_CONSOLE)
      prv_put_connection_event(session, true);
#endif
      break;
    case PBL_PP_SESSION_CLOSED:
      prv_put_session_events(session, false);
#if defined(CONFIG_PP_TRANSPORT_CONSOLE)
      prv_put_connection_event(session, false);
#endif
      break;
    case PBL_PP_SESSION_REMOTE_INFO:
      prv_put_remote_info_event(session);
      break;
    default:
      break;
  }
}

PBL_PP_SESSION_LISTENER_DEFINE(events, prv_session_cb, nullptr);
