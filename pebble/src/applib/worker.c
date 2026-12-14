/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/logging/logging.h>

#include <pebble/applib/worker.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/syscall/syscall.h>

// -------------------------------------------------------------------------------------------------
void worker_event_loop(void) {
  while (1) {
    struct pbl_task_call call;
    sys_process_get_call(&call);

    if (call.fn == nullptr) {
      // We're done here. Return the worker's main function.
      return;
    }

    call.fn(call.data);
  }
}

// -------------------------------------------------------------------------------------------------
void worker_launch_app(void) {
  sys_launch_app_for_worker();
}
