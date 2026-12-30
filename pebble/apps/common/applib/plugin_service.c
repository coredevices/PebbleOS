/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/plugin_service.h>
#include <pebble/applib/plugin_service_private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/plugin_service.h>
#include <pebble/syscalls.h>

APPLIB_TYPE_SIZE(PluginServiceEntry, 16, 24);

// ---------------------------------------------------------------------------------------------------------------
// Get our state variables
static PluginServiceState *prv_get_state(void) {
  const PebbleTask task = pebble_task_get_current();
  if (task == PebbleTask_App) {
    return app_state_get_plugin_service();
  } else {
    PBL_ASSERTN(task == PebbleTask_Worker);
    return worker_state_get_plugin_service();
  }
}

// ---------------------------------------------------------------------------------------------------------------
// Lookup the plugin service index from the UUID. We store the index in the event structure instead
// of the UUID
//  so that we have payload room.
static int16_t prv_get_service_index(Uuid *uuid) {
  return sys_plugin_service_get_index(uuid);
}

// ---------------------------------------------------------------------------------------------------------------
// Used by list_find to locate the handler for a specific service index.
static bool prv_service_filter(ListNode *node, void *tp) {
  PluginServiceEntry *info = (PluginServiceEntry *)node;
  uint16_t service_idx = (uint16_t)(uintptr_t)tp;
  return (info->service_index == service_idx);
}

// ---------------------------------------------------------------------------------------------------------------
// Runs on this task for every event the kernel posts to it: looks up the user-supplied callback of
// the service index of the event and passes control to it.
void plugin_service__received(void *token) {
  uint16_t service_index;
  uint8_t type;
  PluginEventData data;
  if (!sys_plugin_service_take(token, &service_index, &type, &data)) {
    return;
  }

  PluginServiceState *state = prv_get_state();

  ListNode *found;
  ListNode *list = &state->subscribed_services;
  found = list_find(list, prv_service_filter, (void *)(uintptr_t)service_index);
  if (!found) {
    return;
  }

  // Call the handler provided by the client
  PluginServiceEntry *entry = (PluginServiceEntry *)found;
  entry->handler(type, &data);
}

// ---------------------------------------------------------------------------------------------------------------
// Subscribe to a specific plug-in service by uuid.
bool plugin_service_subscribe(Uuid *uuid, PluginServiceHandler handler) {
  PluginServiceState *state = prv_get_state();
  int16_t service_index = prv_get_service_index(uuid);
  if (service_index < 0) {
    return false;
  }

  ListNode *list = &state->subscribed_services;
  if (list_find(list, prv_service_filter, (void *)(uintptr_t)service_index)) {
    PBL_LOG_DBG("Plug service handler already subscribed");
    return false;
  }

  // Add to handlers list
  PluginServiceEntry *entry = applib_type_zalloc(PluginServiceEntry);
  if (!entry) {
    PBL_LOG_ERR("OOM in plugin_service_subscribe");
    return false;
  }
  entry->service_index = service_index;
  entry->handler = handler;
  list_append(list, &entry->list_node);
  sys_plugin_service_subscribe(service_index, true);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Unsubscribe from a specific plug-in service by uuid.
bool plugin_service_unsubscribe(Uuid *uuid) {
  PluginServiceState *state = prv_get_state();
  int16_t service_index = prv_get_service_index(uuid);
  if (service_index < 0) {
    return true;
  }

  ListNode *found;
  ListNode *list = &state->subscribed_services;
  found = list_find(list, prv_service_filter, (void *)(uintptr_t)service_index);
  if (!found) {
    PBL_LOG_DBG("Plug service handler already unsubscribed");
    return true;
  }

  sys_plugin_service_subscribe(service_index, false);
  list_remove(found, nullptr, nullptr);
  applib_free(found);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Send an event to all registered subscribers of the given plugin service identified by UUID.
void plugin_service_send_event(Uuid *uuid, uint8_t type, PluginEventData *data) {
  int16_t service_index = prv_get_service_index(uuid);
  if (service_index < 0) {
    return;
  }

  sys_plugin_service_send(service_index, type, data);
}

// ---------------------------------------------------------------------------------------------------------------
// Init our state variables.
void plugin_service_state_init(PluginServiceState *state) {
  *state = (PluginServiceState){};
}
