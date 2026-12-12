/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/fatal.h>

#include <pebble/applib/connection_service.h>
#include <pebble/applib/connection_service_private.h>
#include <pebble/core/comm_session.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/debounced_connection_service.h>
#include <pebble/syscall/syscall.h>

static ConnectionServiceState *prv_get_state(void) {
  PebbleTask task = pebble_task_get_current();

  if (task == PebbleTask_App) {
    return app_state_get_connection_service_state();
  } else if (task == PebbleTask_Worker) {
    return worker_state_get_connection_service_state();
  }

  pbl_panic();
}

static void prv_do_handle(void *data, void *context) {
  ConnectionServiceState *state = prv_get_state();
  const PebbleCommSessionEvent event = comm_session_event_unpack(data);

  ConnectionHandler handler = (event.is_system ? state->handlers.pebble_app_connection_handler
                                               : state->handlers.pebblekit_connection_handler);

  if (handler) {
    handler(event.is_open);
  }
}

bool connection_service_peek_pebble_app_connection(void) {
  return sys_mobile_app_is_connected_debounced();
}

bool connection_service_peek_pebblekit_connection(void) {
  return sys_pebblekit_is_connected_debounced();
}

void connection_service_unsubscribe(void) {
  ConnectionServiceState *state = prv_get_state();
  observer_remove(&state->observer);
  memset(&state->handlers, 0x0, sizeof(state->handlers));
}

void connection_service_subscribe(ConnectionHandlers conn_handlers) {
  ConnectionServiceState *state = prv_get_state();
  state->handlers = conn_handlers;
  // Subscribing again keeps a single observer
  observer_remove(&state->observer);
  observer_add(&state->observer);
}

void connection_service_state_init(ConnectionServiceState *state) {
  *state = (ConnectionServiceState){
    .observer = {
      .observers = &debounced_connection_observers,
      .fn = prv_do_handle,
    },
  };
}

// Deprecated routines kept around for backward compile compatibility

void bluetooth_connection_service_subscribe(ConnectionHandler handler) {
  ConnectionHandlers conn_handlers = {
    .pebble_app_connection_handler = handler,
    .pebblekit_connection_handler = nullptr
  };
  connection_service_subscribe(conn_handlers);
}

void bluetooth_connection_service_unsubscribe(void) {
  connection_service_unsubscribe();
}

bool bluetooth_connection_service_peek(void) {
  return connection_service_peek_pebble_app_connection();
}
