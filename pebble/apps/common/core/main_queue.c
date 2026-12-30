/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/msgq.h>
#include <pbl/kernel/poll.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>

#include <pebble/core/main_queue.h>
#include <pebble/system/die.h>
#include <pebble/system/reboot_reason.h>

#define MAX_KERNEL_CALLS      32
#define MAX_FROM_APP_CALLS    10
#define MAX_FROM_WORKER_CALLS 5
#define MAX_FROM_MAIN_CALLS   14

static PBL_MSGQ_DEFINE(s_kernel_queue, sizeof(struct pbl_task_call), MAX_KERNEL_CALLS);
static PBL_MSGQ_DEFINE(s_from_app_queue, sizeof(struct pbl_task_call), MAX_FROM_APP_CALLS);
static PBL_MSGQ_DEFINE(s_from_worker_queue, sizeof(struct pbl_task_call), MAX_FROM_WORKER_CALLS);

// Main never deadlocks queueing calls to itself: only Main uses this queue, it never queues more
// than MAX_FROM_MAIN_CALLS while running one, and it always empties this queue first.
static PBL_MSGQ_DEFINE(s_from_main_queue, sizeof(struct pbl_task_call), MAX_FROM_MAIN_CALLS);

static PBL_POLL_GROUP_DEFINE(s_queues);

static uintptr_t s_current_call;

// Kernel queue entries by function, visible in coredumps to diagnose EventQueueFull reboots.
#define CALL_TRACKER_MAX_ENTRIES 16
struct prv_call_tracker_entry {
  uintptr_t fn;
  uint8_t count;
};
static struct prv_call_tracker_entry s_call_tracker[CALL_TRACKER_MAX_ENTRIES];

static void prv_call_tracker_push(uintptr_t fn) {
  int empty_slot = -1;
  for (int i = 0; i < CALL_TRACKER_MAX_ENTRIES; i++) {
    if (s_call_tracker[i].fn == fn) {
      s_call_tracker[i].count++;
      return;
    }
    if (empty_slot < 0 && s_call_tracker[i].count == 0) {
      empty_slot = i;
    }
  }
  if (empty_slot >= 0) {
    s_call_tracker[empty_slot].fn = fn;
    s_call_tracker[empty_slot].count = 1;
  }
}

static void prv_call_tracker_pop(uintptr_t fn) {
  for (int i = 0; i < CALL_TRACKER_MAX_ENTRIES; i++) {
    if (s_call_tracker[i].fn == fn) {
      if (--s_call_tracker[i].count == 0) {
        s_call_tracker[i].fn = 0;
      }
      return;
    }
  }
}

void main_queue_init(void) {
  pbl_poll_group_add(&s_queues, &s_from_main_queue);
  pbl_poll_group_add(&s_queues, &s_kernel_queue);
  pbl_poll_group_add(&s_queues, &s_from_app_queue);
  pbl_poll_group_add(&s_queues, &s_from_worker_queue);
}

static struct pbl_msgq *prv_from_process_queue(PebbleTask task) {
  switch (task) {
    case PebbleTask_App:
      return &s_from_app_queue;
    case PebbleTask_Worker:
      return &s_from_worker_queue;
    default:
      pbl_panic();
  }
}

static void prv_fail(const char *queue_name, uintptr_t saved_lr, const struct pbl_task_call *call) {
  PBL_LOG_ERR("Error, %s queue full, dropped %p", queue_name, (void *)call->fn);
  for (int i = 0; i < CALL_TRACKER_MAX_ENTRIES; i++) {
    if (s_call_tracker[i].count > 0) {
      PBL_LOG_ERR("  call %p: %d", (void *)s_call_tracker[i].fn, s_call_tracker[i].count);
    }
  }

  RebootReason reason = {
    .code = RebootReasonCode_EventQueueFull,
    .event_queue = {
      .push_lr = saved_lr,
      .current_event = s_current_call,
      .dropped_event = (uintptr_t)call->fn,
    },
  };
  reboot_reason_set(&reason);
  reset_due_to_software_failure();
}

static void prv_put(struct pbl_msgq *queue, const char *queue_name, uintptr_t saved_lr,
                    const struct pbl_task_call *call) {
  // Waiting a little lets a backlog drain; a stuck queue reboots before the watchdog would.
  const pbl_timeout_t timeout = pbl_in_isr() ? PBL_NO_WAIT : PBL_MSEC(3000);
  if (pbl_msgq_put(queue, call, timeout) != 0) {
    prv_fail(queue_name, saved_lr, call);
  }
  if (queue == &s_kernel_queue) {
    prv_call_tracker_push((uintptr_t)call->fn);
  }
}

void main_queue_call(pbl_work_call_fn_t fn, void *data) {
  const uintptr_t saved_lr = (uintptr_t)PBL_RETURN_ADDRESS(0);
  const struct pbl_task_call call = {.fn = fn, .data = data};
  if (!pbl_in_isr() && pebble_task_get_current() == PebbleTask_Main) {
    prv_put(&s_from_main_queue, "from_main", saved_lr, &call);
  } else {
    prv_put(&s_kernel_queue, "kernel", saved_lr, &call);
  }
}

bool main_queue_try_call(pbl_work_call_fn_t fn, void *data) {
  const struct pbl_task_call call = {.fn = fn, .data = data};
  struct pbl_msgq *queue = (!pbl_in_isr() && pebble_task_get_current() == PebbleTask_Main)
                               ? &s_from_main_queue
                               : &s_kernel_queue;
  if (pbl_msgq_put(queue, &call, PBL_NO_WAIT) != 0) {
    return false;
  }
  if (queue == &s_kernel_queue) {
    prv_call_tracker_push((uintptr_t)fn);
  }
  return true;
}

void main_queue_call_after_process(PebbleTask task, pbl_work_call_fn_t fn, void *data) {
  const uintptr_t saved_lr = (uintptr_t)PBL_RETURN_ADDRESS(0);
  const struct pbl_task_call call = {.fn = fn, .data = data};
  prv_put(prv_from_process_queue(task), "from_process", saved_lr, &call);
}

void main_queue_call_from_process(pbl_work_call_fn_t fn, void *data) {
  const PebbleTask task = pebble_task_get_current();
  const struct pbl_task_call call = {.fn = fn, .data = data};
  if (pbl_msgq_put(prv_from_process_queue(task), &call, PBL_MSEC(3000)) != 0) {
    PBL_LOG_WRN("%s: queue to Main is full, killing it", pebble_task_get_name(task));
    pbl_syscall_fail();
  }
}

void main_queue_reset_process(PebbleTask task) {
  pbl_msgq_purge(prv_from_process_queue(task));
}

static bool prv_take(struct pbl_task_call *call) {
  // Calls Main queued to itself first, see s_from_main_queue
  if (pbl_msgq_get(&s_from_main_queue, call, PBL_NO_WAIT) == 0) {
    return true;
  }

  struct pbl_msgq *activated = pbl_poll_group_wait(&s_queues, PBL_NO_WAIT);
  if (!activated) {
    return false;
  }

  // The kernel queue before the processes', so a misbehaving app cannot starve Main. A process
  // whose queue fills up blocks itself.
  if (pbl_msgq_get(&s_kernel_queue, call, PBL_NO_WAIT) == 0) {
    prv_call_tracker_pop((uintptr_t)call->fn);
    return true;
  }
  // The activated queue first keeps each process' calls in order
  if ((activated == &s_from_app_queue || activated == &s_from_worker_queue) &&
      pbl_msgq_get(activated, call, PBL_NO_WAIT) == 0) {
    return true;
  }
  return (pbl_msgq_get(&s_from_app_queue, call, PBL_NO_WAIT) == 0) ||
         (pbl_msgq_get(&s_from_worker_queue, call, PBL_NO_WAIT) == 0);
}

bool main_queue_run_one(void) {
  struct pbl_task_call call;
  s_current_call = 0;
  if (!prv_take(&call)) {
    return false;
  }
  s_current_call = (uintptr_t)call.fn;
  call.fn(call.data);
  return true;
}

bool main_queue_pending(void) {
  return !pbl_poll_group_is_empty(&s_queues);
}

void main_queue_set_work(struct pbl_workq *q, struct pbl_work *work) {
  pbl_poll_group_set_work(&s_queues, q, work);
}
