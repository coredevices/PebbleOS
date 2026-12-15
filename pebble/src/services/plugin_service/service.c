/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>
#include <pbl/util/list.h>

#include <pebble/applib/plugin_service_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/services/plugin_service.h>
#include <pebble/syscall/syscall.h>

PBL_LOG_MODULE_DEFINE(service_plugin_service, CONFIG_SERVICE_PLUGIN_SERVICE_LOG_LEVEL);

// One for every service UUID that a process subscribed or sent to
typedef struct {
  ListNode list_node;
  uint16_t service_index;
  PebbleTaskBitset holders;     // tasks that requested the index
  PebbleTaskBitset subscribers; // tasks that take the events of the index
  Uuid uuid;
} PluginUUIDEntry;

// An event waiting for a process to take it
typedef struct {
  ListNode list_node;
  PebbleTask task;
  uint8_t type;
  uint16_t service_index;
  PluginEventData data;
} PluginPendingEvent;

// A process that leaves its events untaken stops getting them
#define MAX_PENDING_PER_TASK 8

static uint16_t s_next_service_index;
static ListNode s_plugin_list;
static ListNode *s_pending;
static PBL_MUTEX_DEFINE(s_mutex);

static bool prv_service_filter(ListNode *node, void *tp) {
  return uuid_equal(&((PluginUUIDEntry *)node)->uuid, (Uuid *)tp);
}

static bool prv_index_filter(ListNode *node, void *tp) {
  return ((PluginUUIDEntry *)node)->service_index == (uint16_t)(uintptr_t)tp;
}

static bool prv_is_unheld_entry(ListNode *node, void *unused) {
  return ((PluginUUIDEntry *)node)->holders == 0;
}

static const Uuid *prv_own_uuid(void) {
  return &sys_process_manager_get_current_process_md()->uuid;
}

int16_t plugin_service_get_index(const Uuid *uuid, PebbleTask task) {
  if (uuid == nullptr) {
    uuid = prv_own_uuid();
  }

  int16_t result = -1;

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);

  // s_plugin_list is only the list head
  ListNode *found = list_find(s_plugin_list.next, prv_service_filter, (void *)uuid);
  if (found) {
    ((PluginUUIDEntry *)found)->holders |= (1 << task);
    result = ((PluginUUIDEntry *)found)->service_index;
    goto unlock;
  }

  PluginUUIDEntry *entry;
  if (s_next_service_index >= CONFIG_SERVICE_PLUGIN_SERVICE_MAX_SERVICES) {
    entry = (PluginUUIDEntry *)list_find(s_plugin_list.next, prv_is_unheld_entry, nullptr);
    if (entry == nullptr) {
      PBL_LOG_WRN("Too many plugin services");
      goto unlock;
    }
  } else {
    entry = pbl_zalloc_check(sizeof(PluginUUIDEntry));
    entry->service_index = ++s_next_service_index;
    list_append(&s_plugin_list, &entry->list_node);
  }
  entry->uuid = *uuid;
  entry->holders = (1 << task);
  result = entry->service_index;

unlock:
  pbl_mutex_unlock(&s_mutex);
  return result;
}

bool plugin_service_is_own_uuid(const Uuid *uuid) {
  return uuid_equal(uuid, prv_own_uuid());
}

bool plugin_service_owns_index(uint16_t index, PebbleTask task) {
  return plugin_service_get_index(prv_own_uuid(), task) == index;
}

void plugin_service_set_subscribed(uint16_t index, PebbleTask task, bool subscribe) {
  const PebbleTaskBitset task_bit = (1 << task);
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  PluginUUIDEntry *entry =
      (PluginUUIDEntry *)list_find(s_plugin_list.next, prv_index_filter, (void *)(uintptr_t)index);
  if (entry != nullptr) {
    if (subscribe) {
      entry->holders |= task_bit;
      entry->subscribers |= task_bit;
    } else {
      entry->subscribers &= ~task_bit;
    }
  }
  pbl_mutex_unlock(&s_mutex);
}

//! Whether a task subscribed to the service and runs the process of the service
static bool prv_is_recipient(uint16_t index, PebbleTask task, const PebbleProcessMd *md) {
  if (md == nullptr) {
    return false;
  }
  const PluginUUIDEntry *entry =
      (PluginUUIDEntry *)list_find(s_plugin_list.next, prv_index_filter, (void *)(uintptr_t)index);
  return entry && (entry->subscribers & (1 << task)) && uuid_equal(&entry->uuid, &md->uuid);
}

//! Expects s_mutex is held by caller
static PluginPendingEvent *prv_pending_alloc(PebbleTask task) {
  uint32_t num_pending = 0;
  for (ListNode *node = s_pending; node != nullptr; node = list_get_next(node)) {
    if (((PluginPendingEvent *)node)->task == task) {
      num_pending++;
    }
  }
  if (num_pending >= MAX_PENDING_PER_TASK) {
    PBL_LOG_DBG("%s takes no events, dropped one", pebble_task_get_name(task));
    return nullptr;
  }

  PluginPendingEvent *event = pbl_zalloc(sizeof(*event));
  if (event == nullptr) {
    PBL_LOG_WRN("Out of memory, dropped an event");
  }
  return event;
}

// App/worker messages only go to the subscribed processes of the app that sent them
void plugin_service_post_event(uint16_t index, uint8_t type, const PluginEventData *data) {
  static const PebbleTask s_recipients[] = {PebbleTask_App, PebbleTask_Worker};
  for (size_t i = 0; i < sizeof(s_recipients) / sizeof(s_recipients[0]); i++) {
    const PebbleTask task = s_recipients[i];
    const PebbleProcessMd *md = (task == PebbleTask_App) ? app_manager_get_current_app_md()
                                                         : worker_manager_get_current_worker_md();
    pbl_mutex_lock(&s_mutex, PBL_FOREVER);
    PluginPendingEvent *event =
        prv_is_recipient(index, task, md) ? prv_pending_alloc(task) : nullptr;
    if (event) {
      *event = (PluginPendingEvent){
        .task = task,
        .type = type,
        .service_index = index,
        .data = *data,
      };
      // Posted with the mutex held: the process takes it, or exits, once it is pending
      if (process_manager_try_call(task, plugin_service__received, event)) {
        s_pending = list_prepend(s_pending, &event->list_node);
      } else {
        pbl_free(event);
      }
    }
    pbl_mutex_unlock(&s_mutex);
  }
}

static bool prv_pending_filter(ListNode *node, void *data) {
  return node == data;
}

bool plugin_service_take_event(void *token, PebbleTask task, uint16_t *index, uint8_t *type,
                               PluginEventData *data) {
  bool found = false;
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  ListNode *node = list_find(s_pending, prv_pending_filter, token);
  if (node != nullptr && ((PluginPendingEvent *)node)->task == task) {
    PluginPendingEvent *event = (PluginPendingEvent *)node;
    *index = event->service_index;
    *type = event->type;
    *data = event->data;
    list_remove(node, &s_pending, nullptr);
    pbl_free(event);
    found = true;
  }
  pbl_mutex_unlock(&s_mutex);
  return found;
}

static bool prv_release_index(ListNode *node, void *context) {
  ((PluginUUIDEntry *)node)->holders &= ~(PebbleTaskBitset)(uintptr_t)context;
  ((PluginUUIDEntry *)node)->subscribers &= ~(PebbleTaskBitset)(uintptr_t)context;
  return true;
}

void plugin_service_clear_task(PebbleTask task) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  list_foreach(s_plugin_list.next, prv_release_index, (void *)(uintptr_t)(1 << task));
  ListNode *node = s_pending;
  while (node != nullptr) {
    ListNode *next = list_get_next(node);
    if (((PluginPendingEvent *)node)->task == task) {
      list_remove(node, &s_pending, nullptr);
      pbl_free(node);
    }
    node = next;
  }
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(int16_t, sys_plugin_service_get_index, (IN_OPT, const Uuid *, uuid)) {
  if (from_user && uuid != nullptr && !plugin_service_is_own_uuid(uuid)) {
    return -1;
  }
  return plugin_service_get_index(uuid, pebble_task_get_current());
}

PBL_SYSCALL(void, sys_plugin_service_subscribe, (VAL, uint16_t, index), (VAL, bool, subscribe)) {
  if (from_user && !plugin_service_owns_index(index, pebble_task_get_current())) {
    pbl_syscall_fail();
  }
  plugin_service_set_subscribed(index, pebble_task_get_current(), subscribe);
}

PBL_SYSCALL(void, sys_plugin_service_send, (VAL, uint16_t, index), (VAL, uint8_t, type),
            (IN, const PluginEventData *, data)) {
  if (from_user && !plugin_service_owns_index(index, pebble_task_get_current())) {
    pbl_syscall_fail();
  }
  plugin_service_post_event(index, type, data);
}

PBL_SYSCALL(bool, sys_plugin_service_take, (VAL, void *, token), (OUT, uint16_t *, index),
            (OUT, uint8_t *, type), (OUT, PluginEventData *, data)) {
  return plugin_service_take_event(token, pebble_task_get_current(), index, type, data);
}
