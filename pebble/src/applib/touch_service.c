/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/fatal.h>

#include <pebble/applib/touch_service.h>
#include <pebble/applib/touch_service_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/observers/observers.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/touch/touch.h>
#include <pebble/syscall/syscall.h>

//! @return the per-task touch service state, or NULL if the current task is
//! not permitted to use the touch service (e.g. background workers, or
//! watchfaces). Callers must no-op when this returns NULL.
static TouchServiceState *prv_get_state(void) {
  PebbleTask task = pebble_task_get_current();
  switch (task) {
    case PebbleTask_App:
      // Touch is reserved for watchapps; watchfaces must not consume it.
      if (sys_app_is_watchface()) {
        return nullptr;
      }
      return app_state_get_touch_service_state();
    case PebbleTask_Main:
      return system_applib_get_touch_service_state();
    case PebbleTask_Worker:
      // Touch is not available to background workers — they have no UI.
      return nullptr;
    default:
      pbl_panic();
  }
}

static void prv_handle_touch_event(void *data, void *context) {
  TouchServiceState *state = prv_get_state();
  if (!state) {
    return;
  }
  bool app_masked;
  const TouchEvent touch = touch_event_unpack(data, &app_masked);
  if (app_masked && (pebble_task_get_current() == PebbleTask_App)) {
    return;
  }
  // The system slot sees each event first, then the app-facing raw slot.
  if (state->system_handler) {
    state->system_handler(&touch, state->system_context);
  }
  if (state->raw_handler) {
    state->raw_handler(&touch, state->raw_context);
  }
}

//! Bring the shared touch observer in line with the slots: keep it while either
//! slot is occupied, drop it once both are empty.
static void prv_update_subscription(TouchServiceState *state) {
  const bool want = (state->system_handler != nullptr) || (state->raw_handler != nullptr);
  if (want && !state->subscribed) {
    state->observer = (struct observer){
      .observers = &touch_observers,
      .fn = prv_handle_touch_event,
    };
    observer_add(&state->observer);
    state->subscribed = true;
  } else if (!want && state->subscribed) {
    observer_remove(&state->observer);
    state->subscribed = false;
  }
}

void touch_service_set_system_handler(TouchServiceHandler handler, void *context) {
  TouchServiceState *state = prv_get_state();
  if (!state) {
    return;
  }
  state->system_handler = handler;
  state->system_context = context;
  prv_update_subscription(state);
}

void touch_service_subscribe(TouchServiceHandler handler, void *context) {
  TouchServiceState *state = prv_get_state();
  if (!state) {
    return;
  }
  state->raw_handler = handler;
  state->raw_context = context;
  sys_touch_reset();
  sys_touch_set_raw_subscribed(handler != nullptr);
  prv_update_subscription(state);
}

void touch_service_unsubscribe(void) {
  TouchServiceState *state = prv_get_state();
  if (!state) {
    return;
  }
  // Clear only the app-facing raw slot; the system slot persists.
  state->raw_handler = nullptr;
  state->raw_context = nullptr;
  sys_touch_set_raw_subscribed(false);
  prv_update_subscription(state);
}

bool touch_service_is_enabled(void) {
  return sys_touch_service_is_enabled();
}

void app_touch_navigation_enable(bool enable) {
  if (pebble_task_get_current() != PebbleTask_App) {
    return;
  }
  app_touch_nav_set_participating(enable);
}

void touch_service_state_init(TouchServiceState *state) {
  *state = (TouchServiceState){};
}
