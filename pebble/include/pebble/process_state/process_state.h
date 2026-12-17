/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/core/pebble_tasks.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>

//! @return the heap of @p task when it is the app or the worker, NULL otherwise.
static inline struct pbl_heap *process_state_get_heap(PebbleTask task) {
  switch (task) {
    case PebbleTask_App:
      return app_state_get_heap();
    case PebbleTask_Worker:
      return worker_state_get_heap();
    default:
      return nullptr;
  }
}
