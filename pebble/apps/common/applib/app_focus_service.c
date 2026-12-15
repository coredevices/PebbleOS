/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/app_focus_service.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/compositor/compositor.h>

static void prv_will_focus(void *data, void *context) {
  AppFocusState *state = app_state_get_app_focus_state();
  if (state->handlers.will_focus) {
    state->handlers.will_focus((bool)(uintptr_t)data);
  }
}

static void prv_did_focus(void *data, void *context) {
  AppFocusState *state = app_state_get_app_focus_state();
  if (state->handlers.did_focus) {
    state->handlers.did_focus((bool)(uintptr_t)data);
  }
}

void app_focus_service_subscribe_handlers(AppFocusHandlers handlers) {
  AppFocusState *state = app_state_get_app_focus_state();

  app_focus_service_unsubscribe();
  if (handlers.did_focus) {
    state->did_focus_subscriber = (struct pbl_wire_subscriber){
      .chan = &app_did_focus_chan,
      .fn = prv_did_focus,
    };
    pbl_wire_subscribe(&state->did_focus_subscriber);
  }
  if (handlers.will_focus) {
    state->will_focus_subscriber = (struct pbl_wire_subscriber){
      .chan = &app_will_focus_chan,
      .fn = prv_will_focus,
    };
    pbl_wire_subscribe(&state->will_focus_subscriber);
  }
  state->handlers = handlers;
}

void app_focus_service_subscribe(AppFocusHandler handler) {
  AppFocusHandlers handlers = (AppFocusHandlers){.will_focus = handler};
  app_focus_service_subscribe_handlers(handlers);
}

void app_focus_service_unsubscribe(void) {
  AppFocusState *state = app_state_get_app_focus_state();
  if (state->handlers.will_focus) {
    pbl_wire_unsubscribe(&state->will_focus_subscriber);
  }
  if (state->handlers.did_focus) {
    pbl_wire_unsubscribe(&state->did_focus_subscriber);
  }
  state->handlers = (AppFocusHandlers){};
}
