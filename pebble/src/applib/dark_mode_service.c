/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/dark_mode_service.h>
#include <pebble/applib/dark_mode_service_private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/shell/system_theme.h>
#include <pebble/syscall/syscall.h>

static void prv_handle_dark_mode_change(void *data, void *context) {
  DarkModeServiceState *state = app_state_get_dark_mode_service_state();
  if (state->handler) {
    state->handler(sys_dark_mode_is_active());
  }
}

void dark_mode_service_subscribe(DarkModeHandler handler) {
  dark_mode_service_unsubscribe();
  if (!handler) {
    return;
  }
  DarkModeServiceState *state = app_state_get_dark_mode_service_state();
  state->handler = handler;
  pbl_wire_subscribe(&state->subscriber);
}

void dark_mode_service_unsubscribe(void) {
  DarkModeServiceState *state = app_state_get_dark_mode_service_state();
  if (state->handler) {
    pbl_wire_unsubscribe(&state->subscriber);
    state->handler = nullptr;
  }
}

bool dark_mode_service_peek(void) {
  return sys_dark_mode_is_active();
}

void dark_mode_service_state_init(DarkModeServiceState *state) {
  *state = (DarkModeServiceState){
    .subscriber = {
      .chan = &dark_mode_chan,
      .fn = prv_handle_dark_mode_change,
    },
  };
}
