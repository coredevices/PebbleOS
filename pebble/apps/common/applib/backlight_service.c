/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/fatal.h>

#include <pebble/applib/backlight_service.h>
#include <pebble/applib/backlight_service_private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/light.h>

static BacklightServiceState *prv_get_state(void) {
  PebbleTask task = pebble_task_get_current();

  if (task == PebbleTask_App) {
    return app_state_get_backlight_service_state();
  } else if (task == PebbleTask_Worker) {
    return worker_state_get_backlight_service_state();
  }

  pbl_panic();
}

static void prv_do_handle(void *data, void *context) {
  BacklightServiceState *state = prv_get_state();
  if (state->handler != nullptr) {
    state->handler((bool)(uintptr_t)data);
  }
}

void backlight_service_subscribe(BacklightHandler handler) {
  BacklightServiceState *state = prv_get_state();
  state->handler = handler;
  pbl_wire_subscribe(&state->subscriber);
}

void backlight_service_unsubscribe(void) {
  BacklightServiceState *state = prv_get_state();
  pbl_wire_unsubscribe(&state->subscriber);
  state->handler = nullptr;
}

void backlight_service_state_init(BacklightServiceState *state) {
  *state = (BacklightServiceState){
    .subscriber = {
      .chan = &backlight_chan,
      .fn = prv_do_handle,
    },
  };
}
