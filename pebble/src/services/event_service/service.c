/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdatomic.h>
#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>

#include <pebble/services/event_service.h>
#ifdef CONFIG_SERVICE_ACTIVITY
#include <pebble/services/activity/health_permission.h>
#endif

#include <pebble/applib/event_service_client.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/syscall/syscall.h>

PBL_LOG_MODULE_DEFINE(service_event_service, CONFIG_SERVICE_EVENT_SERVICE_LOG_LEVEL);

typedef struct {
  int num_subscribers;
  struct pbl_msgq *subscribers[NumPebbleTask];
  EventServiceAddSubscriberCallback add_subscriber_callback;
  EventServiceRemoveSubscriberCallback remove_subscriber_callback;
} EventServiceEntry;

typedef struct {
  ListNode list_node;
  void *ptr;
  PebbleEventType type;
  // There is an intent bit for each task + a special "claimed" bit
  _Atomic uint16_t intents_pending;
} EventServiceBuffer;

static const uint16_t CLAIMED_BIT = (1 << NumPebbleTask);

static EventServiceBuffer *s_event_service_buffers = nullptr;
// Guards s_event_service_buffers, used from Main and from the tasks the buffers are for
static PBL_MUTEX_DEFINE(s_buffers_mutex);

// We dynamically allocate one of these for every service UUID that either a client subscribes to or
// a service publishes an event to.
typedef struct {
  ListNode list_node;
  uint16_t service_index;   // index of the service
  PebbleTaskBitset holders; // tasks that requested the index
  Uuid uuid;                // UUID
} EventPluginUUIDEntry;

static uint16_t s_next_service_index = 0;
static ListNode s_plugin_list;
// This mutex guards the s_plugin_list linked list
static PBL_MUTEX_DEFINE(s_plugin_list_mutex);

// There's an event service for each event so that
// System apps can also use the service
static EventServiceEntry *s_event_services[PEBBLE_NUM_EVENTS];

static unsigned int s_dropped_events;

static void prv_event_service_unsubscribe(PebbleSubscriptionEvent *subscription) {
  EventServiceEntry *service = s_event_services[subscription->event_type];

  if (s_event_services[subscription->event_type] == nullptr) {
    // service does not exist
    PBL_LOG_WRN("Attempted to unsubscribe from %d, no service found", subscription->event_type);
    return;
  }

  if (service->subscribers[subscription->task] == nullptr) {
    // not subscribed
    PBL_LOG_WRN("Attempted to unsubscribe from %d, not subscribed", subscription->event_type);
    return;
  }

  PBL_ASSERTN(service->num_subscribers > 0);
  --service->num_subscribers;
  service->subscribers[subscription->task] = nullptr;
  if (service->remove_subscriber_callback != nullptr) {
    service->remove_subscriber_callback(subscription->task);
  }
}

static void prv_event_service_subscribe(PebbleSubscriptionEvent *subscription) {
  EventServiceEntry *service = s_event_services[subscription->event_type];

  if (service == nullptr) {
    // No event service for this event type, create one
    event_service_init(subscription->event_type, nullptr, nullptr);
    service = s_event_services[subscription->event_type];
  }

  if (service->subscribers[subscription->task]) {
    // already subscribed ?
    PBL_LOG_DBG("already subscribed");
    return;
  }

  if (service->add_subscriber_callback != nullptr) {
    service->add_subscriber_callback(subscription->task);
  }

  service->subscribers[subscription->task] = subscription->event_queue;
  ++service->num_subscribers;
}

void event_service_subscribe_from_main(PebbleSubscriptionEvent *subscription) {
  PBL_ASSERT_TASK(PebbleTask_Main);
  prv_event_service_subscribe(subscription);
}

static bool prv_event_service_send_event(struct pbl_msgq *queue, PebbleEvent *e) {
  PBL_ASSERTN(queue != nullptr);
  bool success = (pbl_msgq_put(queue, e, PBL_NO_WAIT) == 0);
  return success;
}

void event_service_handle_subscription(PebbleSubscriptionEvent *subscription) {
  if (subscription->event_type >= PEBBLE_NUM_EVENTS) {
    PBL_LOG_WRN("Invalid subscription event type %d", subscription->event_type);
    return;
  }

  if (subscription->subscribe) {
    prv_event_service_subscribe(subscription);
  } else {
    prv_event_service_unsubscribe(subscription);
  }
}

static bool prv_release_plugin_indexes(ListNode *node, void *context) {
  ((EventPluginUUIDEntry *)node)->holders &= ~(PebbleTaskBitset)(uintptr_t)context;
  return true;
}

void event_service_clear_process_subscriptions(PebbleTask task) {
  EventServiceEntry *service;

  for (int i = 0; i < PEBBLE_NUM_EVENTS; i++) {
    if ((service = s_event_services[i]) == nullptr) {
      continue;
    }
    if (service->subscribers[task] == nullptr) {
      continue;
    }

    PebbleSubscriptionEvent event = {
      .subscribe = false,
      .task = task,
      .event_type = i,
    };
    prv_event_service_unsubscribe(&event);
  }

  pbl_mutex_lock(&s_plugin_list_mutex, PBL_FOREVER);
  list_foreach(s_plugin_list.next, prv_release_plugin_indexes, (void *)(uintptr_t)(1 << task));
  pbl_mutex_unlock(&s_plugin_list_mutex);
}

void event_service_system_init(void) {
}

void event_service_init(PebbleEventType type,
                        EventServiceAddSubscriberCallback add_subscriber_callback,
                        EventServiceRemoveSubscriberCallback remove_subscriber_callback) {
  if (s_event_services[type] != nullptr) {
    // an event service was already inited, free it
    pbl_free(s_event_services[type]);
  }

  s_event_services[type] = pbl_malloc(sizeof(EventServiceEntry));
  memset(s_event_services[type], 0, sizeof(*s_event_services[type]));
  s_event_services[type]->add_subscriber_callback = add_subscriber_callback;
  s_event_services[type]->remove_subscriber_callback = remove_subscriber_callback;
}

static bool prv_task_is_masked_out(PebbleEvent *e, PebbleTask task) {
  const PebbleTaskBitset task_bit = (1 << task);
  return (e->task_mask & task_bit);
}

static bool prv_steal_buffer(void *buf, EventServiceEntry *service, PebbleEvent *e) {
  uint16_t intents_pending = 0;

  for (int i = 0; i < NumPebbleTask; i++) {
    if (!prv_task_is_masked_out(e, i) && service->subscribers[i]) {
      const PebbleTaskBitset task_bit = (1 << i);
      intents_pending |= task_bit;
    }
  }

  if (intents_pending) {
    EventServiceBuffer *esb = pbl_zalloc_check(sizeof(EventServiceBuffer));
    esb->ptr = buf;
    esb->type = e->type;
    esb->intents_pending = intents_pending;
    list_init(&esb->list_node);
    pbl_mutex_lock(&s_buffers_mutex, PBL_FOREVER);
    s_event_service_buffers =
        (EventServiceBuffer *)list_prepend((ListNode *)s_event_service_buffers, (ListNode *)esb);
    pbl_mutex_unlock(&s_buffers_mutex);
    return true; // we stole the buffer
  } else {
    return false;
  }
}

static bool prv_plugin_index_filter(ListNode *node, void *tp) {
  return ((EventPluginUUIDEntry *)node)->service_index == (uint16_t)(uintptr_t)tp;
}

static bool prv_plugin_index_is_process(uint16_t index, const PebbleProcessMd *md) {
  if (md == nullptr) {
    return false;
  }

  pbl_mutex_lock(&s_plugin_list_mutex, PBL_FOREVER);
  const EventPluginUUIDEntry *entry = (EventPluginUUIDEntry *)list_find(
      s_plugin_list.next, prv_plugin_index_filter, (void *)(uintptr_t)index);
  const bool match = entry && uuid_equal(&entry->uuid, &md->uuid);
  pbl_mutex_unlock(&s_plugin_list_mutex);

  return match;
}

// App/worker messages only go to the processes of the app that sent them.
static void prv_mask_plugin_event_recipients(PebbleEvent *e) {
  const uint16_t index = e->plugin_service.service_index;
  if (!prv_plugin_index_is_process(index, app_manager_get_current_app_md())) {
    e->task_mask |= (1 << PebbleTask_App);
  }
  if (!prv_plugin_index_is_process(index, worker_manager_get_current_worker_md())) {
    e->task_mask |= (1 << PebbleTask_Worker);
  }
}

#ifdef CONFIG_SERVICE_ACTIVITY
static void prv_mask_health_event_recipients(PebbleEvent *e) {
  if (!health_permission_allowed(PebbleTask_App)) {
    e->task_mask |= (1 << PebbleTask_App);
  }
  if (!health_permission_allowed(PebbleTask_Worker)) {
    e->task_mask |= (1 << PebbleTask_Worker);
  }
}
#endif

void event_service_handle_event(PebbleEvent *e) {
  EventServiceEntry *service = s_event_services[e->type];
  if (service == nullptr) {
    return;
  }

  if (e->type == PEBBLE_PLUGIN_SERVICE_EVENT) {
    prv_mask_plugin_event_recipients(e);
  }
#ifdef CONFIG_SERVICE_ACTIVITY
  if (e->type == PEBBLE_HEALTH_SERVICE_EVENT) {
    prv_mask_health_event_recipients(e);
  }
#endif

  bool stolen = false;
  void *buf = event_get_buffer(e);
  if (buf) {
    stolen = prv_steal_buffer(buf, service, e); // FIXME arguments?
  }

  PebbleTask cur_task = pebble_task_get_current();
  for (unsigned i = 0; i < NumPebbleTask; i++) {
    if (!prv_task_is_masked_out(e, i) && service->subscribers[i]) {
      if (i == cur_task) {
        // We will handle this inline, but that has to happen after we copy it into the queues
        // because handling it inline could modify the event
        continue;
      } else {
        if (prv_event_service_send_event(service->subscribers[i], e)) {
          if (PBL_UNLIKELY(s_dropped_events)) {
            PBL_LOG_ERR("Dropped %u events on full queues", s_dropped_events);
            s_dropped_events = 0;
          }
        } else {
          if (s_dropped_events++ == 0) {
            PBL_LOG_ERR("Queue full! %d not delivered to task %d!", (int)e->type, (int)i);
          }
#ifndef CONFIG_RELEASE
          // For 3rd party apps, just close them. For a 1st party app or other task, reboot
          // the watch
          if (i == PebbleTask_App && app_manager_get_current_app_md()->is_unprivileged) {
            app_manager_close_current_app(false);
          } else if (i == PebbleTask_Worker &&
                     worker_manager_get_current_worker_md()->is_unprivileged) {
            worker_manager_close_current_worker(false);
          } else {
            pbl_panic("Event queue of task %d full", (int)i);
          }
#endif
        }
      }
    }
  }

  if (!prv_task_is_masked_out(e, cur_task) && service->subscribers[cur_task]) {
    // we are on the current task, so we just tell the client to handle it inline
    event_service_client_handle_event(e);
  }

  if (stolen) {
    // we stole the buffer from the event, NULL it out
    event_clear_buffer(e);
  }
}

// -------------------------------------------------------------------------------------------------
static bool prv_buffer_find(ListNode *found_node, void *data) {
  EventServiceBuffer *esb = (EventServiceBuffer *)found_node;
  return (esb->ptr == data);
}

bool event_service_is_known_buffer(const void *buf, PebbleEventType type) {
  if (buf == nullptr) {
    return false;
  }
  const uint16_t task_bit = 1 << pebble_task_get_current();
  pbl_mutex_lock(&s_buffers_mutex, PBL_FOREVER);
  // Cast away const for list_find's callback signature; prv_buffer_find only compares.
  const EventServiceBuffer *esb = (EventServiceBuffer *)list_find(
      (ListNode *)s_event_service_buffers, prv_buffer_find, (void *)buf);
  const bool known = esb && (esb->type == type) && (esb->intents_pending & task_bit);
  pbl_mutex_unlock(&s_buffers_mutex);
  return known;
}

static EventServiceBuffer *prv_get_esb_for_event(PebbleEvent *e) {
  void *buf = event_get_buffer(e);
  EventServiceBuffer *esb = nullptr;
  if (buf) {
    esb =
        (EventServiceBuffer *)list_find((ListNode *)s_event_service_buffers, prv_buffer_find, buf);
  }
  return esb;
}

void *event_service_claim_buffer(PebbleEvent *e) {
  pbl_mutex_lock(&s_buffers_mutex, PBL_FOREVER);
  EventServiceBuffer *esb = prv_get_esb_for_event(e);
  if (esb) {
    if (esb->intents_pending & CLAIMED_BIT) {
      // For now only 1 claim at a time is needed, so lets keep things simple and just support that
      PBL_LOG_WRN("Buffer already claimed");
      esb = nullptr;
    } else {
      esb->intents_pending |= CLAIMED_BIT;
    }
  }
  pbl_mutex_unlock(&s_buffers_mutex);
  return esb;
}

void event_service_free_claimed_buffer(void *ref) {
  if (!ref) {
    return;
  }

  EventServiceBuffer *esb = ref;

  pbl_mutex_lock(&s_buffers_mutex, PBL_FOREVER);
  if (esb->intents_pending & CLAIMED_BIT) {
    // If other events still need the buffer removing the claim marker will make things
    // get cleaned up as usual.
    uint16_t intents_pending = atomic_fetch_and(&esb->intents_pending, ~CLAIMED_BIT) & ~CLAIMED_BIT;

    if (!intents_pending) {
      list_remove((ListNode *)esb, (ListNode **)&s_event_service_buffers, nullptr);
      if (esb->ptr) {
        pbl_free(esb->ptr);
        esb->ptr = nullptr;
      }
      pbl_free(esb);
    }
  }
  pbl_mutex_unlock(&s_buffers_mutex);
}

// ---------------------------------------------------------------------------------------------------------------
static bool prv_service_filter(ListNode *node, void *tp) {
  EventPluginUUIDEntry *info = (EventPluginUUIDEntry *)node;
  return uuid_equal(&info->uuid, (Uuid *)tp);
}

static bool prv_is_unheld_entry(ListNode *node, void *unused) {
  return ((EventPluginUUIDEntry *)node)->holders == 0;
}

// ---------------------------------------------------------------------------------------------------------------
// TODO: The applib should force a restriction on the number of plugin service UUIDs that an app can
// subscribe
//          to at once.
static int16_t prv_get_plugin_index(const Uuid *uuid, PebbleTask task) {
  int16_t result = -1;

  pbl_mutex_lock(&s_plugin_list_mutex, PBL_FOREVER);

  // Look for this service UUID, s_plugin_list is only the list head
  ListNode *found = list_find(s_plugin_list.next, prv_service_filter, (void *)uuid);
  if (found) {
    ((EventPluginUUIDEntry *)found)->holders |= (1 << task);
    result = ((EventPluginUUIDEntry *)found)->service_index;
    goto unlock;
  }

  EventPluginUUIDEntry *entry;
  if (s_next_service_index >= CONFIG_SERVICE_EVENT_SERVICE_MAX_PLUGIN_SERVICES) {
    entry = (EventPluginUUIDEntry *)list_find(s_plugin_list.next, prv_is_unheld_entry, nullptr);
    if (entry == nullptr) {
      PBL_LOG_WRN("Too many plugin services");
      goto unlock;
    }
  } else {
    entry = pbl_zalloc_check(sizeof(EventPluginUUIDEntry));
    entry->service_index = ++s_next_service_index;
    list_append(&s_plugin_list, &entry->list_node);
  }
  entry->uuid = *uuid;
  entry->holders = (1 << task);
  result = entry->service_index;

  char uuid_buffer[UUID_STRING_BUFFER_LENGTH];
  uuid_to_string(uuid, uuid_buffer);
  PBL_LOG_DBG("Registered plug-in service %s as index %d", uuid_buffer, result);

unlock:
  pbl_mutex_unlock(&s_plugin_list_mutex);
  return result;
}

//! @param uuid the UUID of the plugin service, or NULL to use uuid of the current process.
//!             Unprivileged callers can only use their own UUID.
//! @return non-negative service index, or -1 if error
PBL_SYSCALL(int16_t, sys_event_service_get_plugin_service_index, (IN_OPT, const Uuid *, uuid)) {
  const Uuid *own_uuid = &sys_process_manager_get_current_process_md()->uuid;
  if (from_user && uuid != nullptr && !uuid_equal(uuid, own_uuid)) {
    return -1;
  }
  if (uuid == nullptr) {
    uuid = own_uuid;
  }
  return prv_get_plugin_index(uuid, pebble_task_get_current());
}

void event_service_cleanup(PebbleEvent *e, PebbleTask task) {
  pbl_mutex_lock(&s_buffers_mutex, PBL_FOREVER);
  EventServiceBuffer *esb = prv_get_esb_for_event(e);

  if (esb) {
    uint16_t task_bit = 1 << task;
    uint16_t intents_pending = atomic_fetch_and(&esb->intents_pending, ~task_bit) & ~task_bit;
    if (intents_pending) {
      // zero out buf so it won't be freed by cleanup. Other tasks are still waiting to use it
      event_clear_buffer(e);
    } else {
      // free the EventServiceBuffer and free the data
      list_remove((ListNode *)esb, (ListNode **)&s_event_service_buffers, nullptr);
      pbl_free(esb);

      event_deinit(e);
    }
  }
  pbl_mutex_unlock(&s_buffers_mutex);
}

PBL_SYSCALL(void, sys_event_service_cleanup, (OUT_BUF, PebbleEvent *, e, sizeof(PebbleEvent))) {
  event_service_cleanup(e, pebble_task_get_current());
}
