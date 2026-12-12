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
    state->did_focus_observer = (struct observer){
      .observers = &app_did_focus_observers,
      .fn = prv_did_focus,
    };
    observer_add(&state->did_focus_observer);
  }
  if (handlers.will_focus) {
    state->will_focus_observer = (struct observer){
      .observers = &app_will_focus_observers,
      .fn = prv_will_focus,
    };
    observer_add(&state->will_focus_observer);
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
    observer_remove(&state->will_focus_observer);
  }
  if (state->handlers.did_focus) {
    observer_remove(&state->did_focus_observer);
  }
  state->handlers = (AppFocusHandlers){};
}
