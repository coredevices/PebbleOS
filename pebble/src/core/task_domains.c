/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/msgq.h>
#include <pbl/wire/wire.h>

#include <pebble/core/event_loop.h>
#include <pebble/core/events.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_domains.h>

static bool prv_main_call(const void *config, pbl_work_call_fn_t fn, void *data) {
  main_work_call(fn, data);
  return true;
}

static bool prv_process_call(const void *config, pbl_work_call_fn_t fn, void *data) {
  struct pbl_msgq *queue = pebble_task_get_to_queue((PebbleTask)(uintptr_t)config);
  const PebbleEvent e = {
    .type = PEBBLE_CALLBACK_EVENT,
    .callback = {.callback = fn, .data = data},
  };
  return (queue != nullptr) && (pbl_msgq_put(queue, &e, PBL_NO_WAIT) == 0);
}

static bool prv_is_current(const void *config) {
  return pebble_task_get_current() == (PebbleTask)(uintptr_t)config;
}

static const struct pbl_wire_domain_ops s_main_ops = {
  .call = prv_main_call,
  .is_current = prv_is_current,
};

static const struct pbl_wire_domain_ops s_process_ops = {
  .call = prv_process_call,
  .is_current = prv_is_current,
};

PBL_WIRE_DOMAIN_DEFINE(pebble_wire_main, &s_main_ops, (void *)(uintptr_t)PebbleTask_Main);
PBL_WIRE_USER_DOMAIN_DEFINE(pebble_wire_app, &s_process_ops, (void *)(uintptr_t)PebbleTask_App);
PBL_WIRE_USER_DOMAIN_DEFINE(pebble_wire_worker, &s_process_ops,
                            (void *)(uintptr_t)PebbleTask_Worker);

struct pbl_wire_domain *pebble_task_wire_domain(PebbleTask task) {
  switch (task) {
    case PebbleTask_Main:
      return &pebble_wire_main;
    case PebbleTask_App:
      return &pebble_wire_app;
    case PebbleTask_Worker:
      return &pebble_wire_worker;
    default:
      return nullptr;
  }
}

PebbleTask pebble_task_for_wire_domain(const struct pbl_wire_domain *domain) {
  for (PebbleTask task = 0; task < NumPebbleTask; task++) {
    if (pebble_task_wire_domain(task) == domain) {
      return task;
    }
  }
  return PebbleTask_Unknown;
}
