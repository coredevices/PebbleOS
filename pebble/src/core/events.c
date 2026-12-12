/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/msgq.h>
#include <pbl/kernel/poll.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

#include <pebble/core/event_loop.h>
#include <pebble/core/events.h>
#include <pebble/services/app_outbox_service.h>
#include <pebble/syscall/syscall.h>
#include <pebble/system/die.h>
#include <pebble/system/reboot_reason.h>

#define MAX_KERNEL_EVENTS      32
#define MAX_FROM_APP_EVENTS    10
#define MAX_FROM_WORKER_EVENTS 5
#define MAX_FROM_MAIN_EVENTS   14

#define PUT_TIMEOUT PBL_MSEC(3000)

static PBL_MSGQ_DEFINE(s_from_app_event_queue, sizeof(PebbleEvent), MAX_FROM_APP_EVENTS);
static PBL_MSGQ_DEFINE(s_from_worker_event_queue, sizeof(PebbleEvent), MAX_FROM_WORKER_EVENTS);
static PBL_POLL_GROUP_DEFINE(s_from_process_queues);

//! An event or a function call waiting on main_workq
struct main_slot {
  struct pbl_work work;
  union {
    struct main_slot *next_free;
    PebbleEvent event;
    struct {
      CallbackEventCallback fn;
      void *data;
    } call;
  };
};

struct main_pool {
  const char *name;
  struct main_slot *slots;
  size_t num_slots;
  size_t num_used;
  struct main_slot *free_head;
  struct pbl_sem free;
};

#define MAIN_POOL_INITIALIZER(_name, _n) \
  {                                      \
    .name = (_name),                     \
    .slots = (struct main_slot[_n]){},   \
    .num_slots = (_n),                   \
    .free = PBL_SEM_INITIALIZER(_n, _n), \
  }

// Main never waits for a slot, as only Main frees them: it has slots of its own, so the other
// tasks filling theirs cannot stop it. It must not post more than MAX_FROM_MAIN_EVENTS while
// handling one item.
static struct main_pool s_kernel_pool = MAIN_POOL_INITIALIZER("kernel", MAX_KERNEL_EVENTS);
static struct main_pool s_main_pool = MAIN_POOL_INITIALIZER("from_main", MAX_FROM_MAIN_EVENTS);

// What Main was handling, for the reboot reason of a full pool
static uint32_t s_current;

void events_init(void) {
#ifndef CONFIG_ARCH_POSIX
  static_assert(sizeof(PebbleEvent) <= 12,
                "You made the PebbleEvent bigger! It should be no more than 12");
#endif

  pbl_poll_group_add(&s_from_process_queues, &s_from_app_event_queue);
  pbl_poll_group_add(&s_from_process_queues, &s_from_worker_event_queue);
}

//! Get the queue a process posts its events to Main through
struct pbl_msgq *event_get_to_kernel_queue(PebbleTask task) {
  if (task == PebbleTask_App) {
    return &s_from_app_event_queue;
  } else if (task == PebbleTask_Worker) {
    return &s_from_worker_event_queue;
  } else {
    pbl_panic();
    return nullptr;
  }
}

static uint32_t prv_event_id(const PebbleEvent *event) {
  if (event->type == PEBBLE_CALLBACK_EVENT) {
    return (uint32_t)(uintptr_t)event->callback.callback;
  }
  return event->type;
}

static bool prv_slot_is_call(const struct main_slot *slot);

static uint32_t prv_slot_id(const struct main_slot *slot) {
  return prv_slot_is_call(slot) ? (uint32_t)(uintptr_t)slot->call.fn : slot->event.type;
}

static void prv_log_pool(const struct main_pool *pool) {
  for (size_t i = 0; i < pool->num_used; i++) {
    const struct main_slot *slot = &pool->slots[i];
    if (pbl_work_is_pending(&slot->work)) {
      PBL_LOG_ERR("  pending %p", (void *)(uintptr_t)prv_slot_id(slot));
    }
  }
}

[[noreturn]] static void prv_pool_full(const struct main_pool *pool, uintptr_t saved_lr,
                                       uint32_t dropped) {
  PBL_LOG_ERR("Error, %s queue full. Dropped %p", pool->name, (void *)(uintptr_t)dropped);
  prv_log_pool(pool);

  RebootReason reason = {
    .code = RebootReasonCode_EventQueueFull,
    .event_queue = {
      .push_lr = saved_lr,
      .current_event = s_current,
      .dropped_event = dropped,
    },
  };
  reboot_reason_set(&reason);
  reset_due_to_software_failure();
}

static struct main_pool *prv_pool_for_caller(void) {
  return (!pbl_in_isr() && pebble_task_get_current() == PebbleTask_Main) ? &s_main_pool
                                                                         : &s_kernel_pool;
}

static struct main_slot *prv_slot_alloc(struct main_pool *pool, pbl_timeout_t timeout) {
  if (pbl_in_isr() || pool == &s_main_pool) {
    timeout = PBL_NO_WAIT;
  }
  if (pbl_sem_take(&pool->free, timeout) != 0) {
    return nullptr;
  }

  pbl_irq_lock();
  struct main_slot *slot;
  if (pool->num_used < pool->num_slots) {
    slot = &pool->slots[pool->num_used++];
  } else {
    slot = pool->free_head;
    pool->free_head = slot->next_free;
  }
  pbl_irq_unlock();
  return slot;
}

static struct main_pool *prv_pool_of(const struct main_slot *slot) {
  const struct main_pool *kp = &s_kernel_pool;
  if (slot >= kp->slots && slot < kp->slots + kp->num_slots) {
    return &s_kernel_pool;
  }
  return &s_main_pool;
}

static void prv_slot_free(struct main_slot *slot) {
  struct main_pool *pool = prv_pool_of(slot);

  pbl_irq_lock();
  slot->next_free = pool->free_head;
  pool->free_head = slot;
  pbl_irq_unlock();
  pbl_sem_give(&pool->free);
}

static void prv_event_fn(struct pbl_work *work) {
  struct main_slot *slot = PBL_CONTAINER_OF(work, struct main_slot, work);
  // Static to save stack space; the slot is free while the event is handled
  static PebbleEvent e;

  e = slot->event;
  prv_slot_free(slot);

  s_current = prv_event_id(&e);
  main_handle_event(&e);
  s_current = 0;
}

static void prv_call_fn(struct pbl_work *work) {
  struct main_slot *slot = PBL_CONTAINER_OF(work, struct main_slot, work);
  const CallbackEventCallback fn = slot->call.fn;
  void *data = slot->call.data;

  prv_slot_free(slot);

  s_current = (uint32_t)(uintptr_t)fn;
  fn(data);
  s_current = 0;
}

static bool prv_slot_is_call(const struct main_slot *slot) {
  return slot->work.fn == prv_call_fn;
}

static bool prv_put(struct main_pool *pool, const PebbleEvent *event, pbl_timeout_t timeout) {
  struct main_slot *slot = prv_slot_alloc(pool, timeout);
  if (slot == nullptr) {
    return false;
  }
  slot->event = *event;
  pbl_work_init(&slot->work, prv_event_fn);
  pbl_work_submit(&main_workq, &slot->work);
  return true;
}

static bool prv_call(struct main_pool *pool, CallbackEventCallback fn, void *data,
                     pbl_timeout_t timeout) {
  struct main_slot *slot = prv_slot_alloc(pool, timeout);
  if (slot == nullptr) {
    return false;
  }
  slot->call.fn = fn;
  slot->call.data = data;
  pbl_work_init(&slot->work, prv_call_fn);
  pbl_work_submit(&main_workq, &slot->work);
  return true;
}

void event_deinit(PebbleEvent *event) {
  void *buffer = event_get_buffer(event);
  if (buffer) {
    pbl_free(buffer);
    event_clear_buffer(event);
  }
}

void event_put(PebbleEvent *event) {
  uintptr_t saved_lr = (uintptr_t)PBL_RETURN_ADDRESS(0);
  struct main_pool *pool = prv_pool_for_caller();

  if (!prv_put(pool, event, PUT_TIMEOUT)) {
    prv_pool_full(pool, saved_lr, prv_event_id(event));
  }
}

void event_put_isr(PebbleEvent *event) {
  event_put(event);
}

bool event_try_put(PebbleEvent *event) {
  return prv_put(prv_pool_for_caller(), event, PBL_NO_WAIT);
}

void main_work_call(CallbackEventCallback fn, void *data) {
  uintptr_t saved_lr = (uintptr_t)PBL_RETURN_ADDRESS(0);
  struct main_pool *pool = prv_pool_for_caller();

  if (!prv_call(pool, fn, data, PUT_TIMEOUT)) {
    prv_pool_full(pool, saved_lr, (uint32_t)(uintptr_t)fn);
  }
}

bool main_work_try_call(CallbackEventCallback fn, void *data) {
  return prv_call(prv_pool_for_caller(), fn, data, PBL_NO_WAIT);
}

void event_put_from_process(PebbleTask task, PebbleEvent *event) {
  uintptr_t saved_lr = (uintptr_t)PBL_RETURN_ADDRESS(0);

  if (pbl_msgq_put(event_get_to_kernel_queue(task), event, PUT_TIMEOUT) != 0) {
    PBL_LOG_ERR("Error, from %s queue full. Type %u", (task == PebbleTask_App) ? "app" : "worker",
                event->type);
    RebootReason reason = {
      .code = RebootReasonCode_EventQueueFull,
      .event_queue = {
        .push_lr = saved_lr,
        .current_event = s_current,
        .dropped_event = prv_event_id(event),
      },
    };
    reboot_reason_set(&reason);
    reset_due_to_software_failure();
  }
}

bool event_try_put_from_process(PebbleTask task, PebbleEvent *event) {
  return pbl_msgq_put(event_get_to_kernel_queue(task), event, PUT_TIMEOUT) == 0;
}

static void prv_process_work(struct pbl_work *work) {
  // Static to save stack space
  static PebbleEvent e;

  struct pbl_msgq *q = pbl_poll_group_wait(&s_from_process_queues, PBL_NO_WAIT);
  if ((q != nullptr) && (pbl_msgq_get(q, &e, PBL_NO_WAIT) == 0)) {
    s_current = prv_event_id(&e);
    main_handle_event(&e);
    s_current = 0;
  }

  if (!pbl_poll_group_is_empty(&s_from_process_queues)) {
    pbl_work_submit(&main_workq, work);
  }
}

static PBL_WORK_DEFINE(s_process_work, prv_process_work);

void events_start(void) {
  pbl_poll_group_set_work(&s_from_process_queues, &main_workq, &s_process_work);
}

static void *prv_buffer_slot(PebbleEvent *event) {
  switch (event->type) {
    case PEBBLE_SYS_NOTIFICATION_EVENT:
      if (event->sys_notification.type == NotificationActionResult) {
        return &event->sys_notification.action_result;
      } else if ((event->sys_notification.type == NotificationAdded) ||
                 (event->sys_notification.type == NotificationRemoved) ||
                 (event->sys_notification.type == NotificationActedUpon)) {
        return &event->sys_notification.notification_id;
      }
      break;

    case PEBBLE_BLOBDB_EVENT:
      return &event->blob_db.key;

    case PEBBLE_BT_PAIRING_EVENT:
      if (event->bluetooth.pair.type == PebbleBluetoothPairEventTypePairingUserConfirmation) {
        return &event->bluetooth.pair.confirmation_info;
      }
      break;

    case PEBBLE_APP_LAUNCH_EVENT:
      return &event->launch_app.data;

    case PEBBLE_VOICE_SERVICE_EVENT:
      return &event->voice_service.data;

    case PEBBLE_REMINDER_EVENT:
      return &event->reminder.reminder_id;

    case PEBBLE_APP_GLANCE_EVENT:
      return &event->app_glance.app_uuid;

    case PEBBLE_TIMELINE_PEEK_EVENT:
      return &event->timeline_peek.item_id;

    default:
      break; // Nothing to do!
  }

  return nullptr;
}

void *event_get_buffer(PebbleEvent *event) {
  void *slot = prv_buffer_slot(event);
  void *buffer = nullptr;
  if (slot) {
    memcpy(&buffer, slot, sizeof(buffer));
  }
  return buffer;
}

void event_clear_buffer(PebbleEvent *event) {
  void *slot = prv_buffer_slot(event);
  if (slot) {
    memset(slot, 0, sizeof(void *));
  }
}

void event_cleanup(PebbleEvent *event) {
  event_deinit(event);

#ifndef CONFIG_RELEASE
  // Hopefully this will catch some use after free evil
  *event = (PebbleEvent){};
#endif
}

void event_reset_from_process_queue(PebbleTask task) {
  struct pbl_msgq *reset_queue;
  if (task == PebbleTask_App) {
    reset_queue = &s_from_app_event_queue;
  } else if (task == PebbleTask_Worker) {
    reset_queue = &s_from_worker_event_queue;
  } else {
    pbl_panic();
  }
  event_queue_cleanup_and_reset(reset_queue);
}

void event_queue_cleanup_and_reset(struct pbl_msgq *queue) {
  int num_events_in_queue = pbl_msgq_num_used(queue);
  PebbleEvent event;
  for (int i = 0; i < num_events_in_queue; ++i) {
    // The queue's consumer may take events while it is being drained
    if (pbl_msgq_get(queue, &event, PBL_NO_WAIT) != 0) {
      break;
    }
    // event service does some book-keeping about events, notify it that we're dropping these.
    sys_event_service_cleanup(&event);
#ifdef CONFIG_SERVICE_APP_OUTBOX_SERVICE
    // app outbox service messages need to be cleaned up:
    app_outbox_service_cleanup_event(&event);
#endif
    // cleanup the event, free associated memory if applicable
    event_cleanup(&event);
  }

  pbl_msgq_purge(queue);
}
