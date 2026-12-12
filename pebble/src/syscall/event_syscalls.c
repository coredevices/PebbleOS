/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>

#include <pebble/core/system_applib_state.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/syscall/syscall.h>

PBL_SYSCALL(void, sys_current_process_schedule_callback, (VAL, CallbackEventCallback, async_cb),
            (VAL, void *, ctx)) {
  // No userspace buffer assertion for ctx needed, because it won't be accessed by the kernel.

  PebbleEvent event = {
    .type = PEBBLE_CALLBACK_EVENT,
    .callback = {
      .callback = async_cb,
      .data = ctx,
    },
  };
  const PebbleTask task = pebble_task_get_current();
  PBL_ASSERTN(task == PebbleTask_App || task == PebbleTask_Worker);
  process_manager_send_event_to_process(task, &event);
}

PBL_SYSCALL(uint32_t, sys_process_events_waiting, (VAL, PebbleTask, task)) {
  // process_manager_process_events_waiting -> prv_get_context_for_task
  // PBL_ASSERTN()s for anything other than App or Worker. Without this guard
  // an unprivileged app can pass any other PebbleTask value and panic the
  // kernel from a syscall. Pin the caller to its own task instead.
  if (from_user) {
    task = pebble_task_get_current();
  }
  return process_manager_process_events_waiting(task);
}
