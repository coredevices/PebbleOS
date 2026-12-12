/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mpu.h>
#include <pbl/kernel/msgq.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>

#include <pebble/core/event_loop.h>
#include <pebble/core/events.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/observers/observers.h>

PBL_LOG_MODULE_DEFINE(observers, CONFIG_OBSERVERS_LOG_LEVEL);

PBL_ITERABLE_SECTION_DECLARE(const struct observers__entry, observers);

// Observers of each task, in its memory. Tasks read their list; only syscalls change it.
PBL_KERNEL_READONLY_DATA static struct observer *s_observers[NumPebbleTask];

static bool prv_is_registered(const struct observers *observers) {
  PBL_ITERABLE_SECTION_FOREACH(const struct observers__entry, observers, e) {
    if (e->observers == observers) {
      return true;
    }
  }
  return false;
}

static void prv_verify(const struct observer *observer, bool from_user) {
  if (from_user) {
    pbl_syscall_verify_user(observer, sizeof(*observer));
  }
}

static bool prv_task_observes(PebbleTask task, const struct observers *observers, bool from_user) {
  for (const struct observer *o = s_observers[task]; o != nullptr; o = o->next) {
    prv_verify(o, from_user);
    if (o->observers == observers) {
      return true;
    }
  }
  return false;
}

struct prv_changed {
  struct observers *observers;
  PebbleTask task;
  bool observing;
};

static void prv_changed_on_main(void *data) {
  const struct prv_changed *changed = data;
  changed->observers->changed(changed->task, changed->observing);
}

//! @return Whether the task's bit changed
static bool prv_set_bit(struct observers *observers, PebbleTask task, bool on) {
  const PebbleTaskBitset bit = (PebbleTaskBitset)(1 << task);
  pbl_irq_lock();
  const bool was_on = (observers->tasks & bit) != 0;
  if (on) {
    observers->tasks |= bit;
  } else {
    observers->tasks &= ~bit;
  }
  pbl_irq_unlock();
  return was_on != on;
}

static void prv_set(struct observers *observers, PebbleTask task, bool on) {
  if (prv_set_bit(observers, task, on) && (observers->changed != nullptr)) {
    main_work_call_copy(
        prv_changed_on_main,
        &(struct prv_changed){.observers = observers, .task = task, .observing = on},
        sizeof(struct prv_changed));
  }
}

PBL_SYSCALL(void, observer_add, (VAL, struct observer *, observer)) {
  const PebbleTask task = pebble_task_get_current();
  PBL_ASSERTN(task < NumPebbleTask);
  prv_verify(observer, from_user);
  struct observers *observers = observer->observers;
  if (from_user && !prv_is_registered(observers)) {
    pbl_syscall_fail();
  }

  // Appended, so observers run in the order they were added
  struct observer *tail = nullptr;
  for (struct observer *o = s_observers[task]; o != nullptr; o = o->next) {
    prv_verify(o, from_user);
    if (o == observer) {
      return;
    }
    tail = o;
  }

  const bool first = !prv_task_observes(task, observers, from_user);
  observer->next = nullptr;
  if (tail != nullptr) {
    tail->next = observer;
  } else {
    PBL_KERNEL_READONLY_DATA_SET(s_observers[task], observer);
  }
  if (first) {
    prv_set(observers, task, true);
  }
}

PBL_SYSCALL(void, observer_remove, (VAL, struct observer *, observer)) {
  const PebbleTask task = pebble_task_get_current();
  PBL_ASSERTN(task < NumPebbleTask);

  struct observer *prev = nullptr;
  for (struct observer *o = s_observers[task]; o != nullptr; prev = o, o = o->next) {
    prv_verify(o, from_user);
    if (o != observer) {
      continue;
    }
    if (prev != nullptr) {
      prev->next = o->next;
    } else {
      PBL_KERNEL_READONLY_DATA_SET(s_observers[task], o->next);
    }
    if (!prv_task_observes(task, o->observers, from_user)) {
      prv_set(o->observers, task, false);
    }
    return;
  }
}

void observers__dispatch(struct observers *observers, void *data) {
  const struct observer *o = s_observers[pebble_task_get_current()];
  while (o != nullptr) {
    // The function may remove its observer
    const struct observer *next = o->next;
    if (o->observers == observers) {
      o->fn(data, o->context);
    }
    o = next;
  }
}

static void prv_post(PebbleTask task, struct observers *observers, void *data) {
  if (task == PebbleTask_Main) {
    main_work_call(observers->dispatch, data);
    return;
  }

  struct pbl_msgq *queue = pebble_task_get_to_queue(task);
  const PebbleEvent e = {
    .type = PEBBLE_CALLBACK_EVENT,
    .callback = {.callback = observers->dispatch, .data = data},
  };
  if ((queue == nullptr) || (pbl_msgq_put(queue, &e, PBL_NO_WAIT) != 0)) {
    PBL_LOG_WRN("Dropped a notification for %s", pebble_task_get_name(task));
  }
}

void observers_notify(struct observers *observers, void *data) {
  const PebbleTaskBitset tasks = observers->tasks;
  for (PebbleTask task = 0; task < NumPebbleTask; task++) {
    if (tasks & (1 << task)) {
      prv_post(task, observers, data);
    }
  }
}

void observers_clear_task(PebbleTask task) {
  PBL_KERNEL_READONLY_DATA_SET(s_observers[task], (struct observer *)nullptr);
  PBL_ITERABLE_SECTION_FOREACH(const struct observers__entry, observers, e) {
    if (prv_set_bit(e->observers, task, false) && (e->observers->changed != nullptr)) {
      e->observers->changed(task, false);
    }
  }
}
