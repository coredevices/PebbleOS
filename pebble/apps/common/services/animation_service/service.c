/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/kernel/syscall.h>
#include <pbl/kernel/work.h>
#include <pbl/util/math.h>

#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/graphics/animation/private.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_state/app_state/app_state.h>

static void prv_timer_callback(struct pbl_work *work);

// The timer used for each task that we support
static PBL_DELAYED_WORK_DEFINE(s_main_timer, prv_timer_callback);
static PBL_DELAYED_WORK_DEFINE(s_app_timer, prv_timer_callback);

static bool s_main_event_pending;
static bool s_app_event_pending;

// ------------------------------------------------------------------------------------------
void animation_service_cleanup(PebbleTask task) {
  PBL_ASSERT_TASK(PebbleTask_Main);

  if (task == PebbleTask_Main) {
    pbl_delayed_work_cancel(&s_main_timer);
    s_main_event_pending = false;
  } else if (task == PebbleTask_App) {
    pbl_delayed_work_cancel(&s_app_timer);
    s_app_event_pending = false;
  }
}

// ------------------------------------------------------------------------------------------
static void prv_timer_callback(struct pbl_work *work) {
  if (work == &s_main_timer.work) {
    if (!s_main_event_pending) {
      s_main_event_pending = true;
      main_work_call(animation_private_timer_callback, (void *)system_applib_get_animation_state());
    }
  } else if (!s_app_event_pending) {
    s_app_event_pending = process_manager_call(PebbleTask_App, animation_private_timer_callback,
                                               (void *)app_state_get_animation_state());
  }
}

// ------------------------------------------------------------------------------------------
int animation_service_ack_event(PebbleTask task) {
  if (task == PebbleTask_Main) {
    s_main_event_pending = false;
  } else if (task == PebbleTask_App) {
    s_app_event_pending = false;
  } else {
    return -EINVAL;
  }
  return 0;
}

PBL_SYSCALL(void, animation_service_timer_event_received) {
  if ((animation_service_ack_event(pebble_task_get_current()) < 0) && from_user) {
    pbl_syscall_fail();
  }
}

// ------------------------------------------------------------------------------------------
int animation_service_schedule(PebbleTask task, uint32_t ms) {
  struct pbl_delayed_work *timer;

  if (task == PebbleTask_Main) {
    timer = &s_main_timer;
  } else if (task == PebbleTask_App) {
    timer = &s_app_timer;
  } else {
    return -EINVAL;
  }

  pbl_delayed_work_reschedule(&pbl_sys_workq_high, timer, PBL_MSEC(ms));
  return 0;
}

PBL_SYSCALL(void, animation_service_timer_schedule, (VAL, uint32_t, ms)) {
  if ((animation_service_schedule(pebble_task_get_current(), ms) < 0) && from_user) {
    pbl_syscall_fail();
  }
}

// ---------------------------------------------------------------------------
// Used for unit tests only
struct pbl_delayed_work *animation_service_test_get_timer(void) {
  return &s_main_timer;
}
