/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>

#include <pebble/applib/tick_timer_service.h>
#include <pebble/applib/tick_timer_service_private.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/clock.h>
#include <pebble/services/tick_timer.h>
#include <pebble/syscall/syscall.h>

// ----------------------------------------------------------------------------------------------------
static TickTimerServiceState *prv_get_state(PebbleTask task) {
  if (task == PebbleTask_Unknown) {
    task = pebble_task_get_current();
  }

  if (task == PebbleTask_App) {
    return app_state_get_tick_timer_service_state();
  } else if (task == PebbleTask_Worker) {
    return worker_state_get_tick_timer_service_state();
  } else if (task == PebbleTask_Main) {
    return system_applib_get_tick_timer_service_state();
  } else {
    pbl_panic();
  }
}

static void prv_handle_tick(time_t tick_time) {
  TickTimerServiceState *state = prv_get_state(PebbleTask_Unknown);
  if (state->handler == nullptr) {
    return;
  }

  TimeUnits units_changed = 0;
  struct pbl_tm currtime;
  sys_localtime_r(&tick_time, &currtime);

  if (!state->first_tick) {
    if (state->last_time.tm_sec != currtime.tm_sec) {
      units_changed |= SECOND_UNIT;
    }
    if (state->last_time.tm_min != currtime.tm_min) {
      units_changed |= MINUTE_UNIT;
    }
    if (state->last_time.tm_hour != currtime.tm_hour) {
      units_changed |= HOUR_UNIT;
    }
    if (state->last_time.tm_mday != currtime.tm_mday) {
      units_changed |= DAY_UNIT;
    }
    if (state->last_time.tm_mon != currtime.tm_mon) {
      units_changed |= MONTH_UNIT;
    }
    if (state->last_time.tm_year != currtime.tm_year) {
      units_changed |= YEAR_UNIT;
    }
  }

  bool is_24h = clock_is_24h_style();
  bool format_changed = (is_24h != state->last_is_24h);
  state->last_is_24h = is_24h;

  if (((state->tick_units & units_changed) != 0) || state->first_tick || format_changed) {
    state->handler(&currtime, units_changed);
  }

  state->last_time = currtime;
  state->first_tick = false;
}

static void do_handle(void *data, void *context) {
  prv_handle_tick((time_t)(uintptr_t)data);
}

static void prv_first_tick(void *data) {
  TickTimerServiceState *state = prv_get_state(PebbleTask_Unknown);
  if (state->first_tick) {
    prv_handle_tick(sys_get_time());
  }
}

void tick_timer_service_init(void) {
  TickTimerServiceState *state = prv_get_state(PebbleTask_Unknown);
  state->handler = nullptr;
}

void tick_timer_service_subscribe(TimeUnits tick_units, TickHandler handler) {
  TickTimerServiceState *state = prv_get_state(PebbleTask_Unknown);
  state->handler = handler;
  state->tick_units = tick_units;
  state->first_tick = true;
  observer_add(&state->observer);
  sys_tick_timer_subscribe(tick_units);
  // The first tick comes once the subscriber returns
  if (pebble_task_get_current() == PebbleTask_Main) {
    main_work_call(prv_first_tick, nullptr);
  } else {
    sys_current_process_schedule_callback(prv_first_tick, nullptr);
  }
  if (pebble_task_get_current() == PebbleTask_App && sys_app_is_watchface()) {
    PBL_ANALYTICS_SET_UNSIGNED(app_tick_timer_second_subscribed,
                               (tick_units & SECOND_UNIT) ? 1 : 0);
  }
}

void tick_timer_service_unsubscribe(void) {
  TickTimerServiceState *state = prv_get_state(PebbleTask_Unknown);
  sys_tick_timer_unsubscribe();
  observer_remove(&state->observer);
  state->handler = nullptr;
  if (pebble_task_get_current() == PebbleTask_App && sys_app_is_watchface()) {
    PBL_ANALYTICS_SET_UNSIGNED(app_tick_timer_second_subscribed, 0);
  }
}

void tick_timer_service_state_init(TickTimerServiceState *state) {
  *state = (TickTimerServiceState){
    .observer = {
      .observers = &tick_timer_observers,
      .fn = do_handle,
    },
  };
}
