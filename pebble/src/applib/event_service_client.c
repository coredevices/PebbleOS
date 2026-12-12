/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/logging/logging.h>
#include <pbl/util/list.h>

#include <pebble/applib/event_service_client.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/event_service.h>
#include <pebble/syscall/syscall.h>

static EventServiceInfo *prv_get_state(void) {
  PebbleTask task = pebble_task_get_current();
  if (task == PebbleTask_App) {
    return app_state_get_event_service_state();
  } else if (task == PebbleTask_Worker) {
    return worker_state_get_event_service_state();
  } else if (task == PebbleTask_Main) {
    return system_applib_get_event_service_state();
  } else {
    pbl_panic();
  }
}

static int event_service_comparator(void *a_data, void *b_data) {
  EventServiceInfo *a = a_data;
  EventServiceInfo *b = b_data;
  return (b->type - a->type);
}

bool event_service_filter(ListNode *node, void *tp) {
  EventServiceInfo *info = (EventServiceInfo *)node;
  return (info->type == (uintptr_t)tp);
}

static void do_handle(EventServiceInfo *info, PebbleEvent *e) {
  PBL_ASSERTN(info->handler != nullptr);
  info->handler(e, info->context);
}

void event_service_client_subscribe(EventServiceInfo *handler) {
  EventServiceInfo *state = prv_get_state();
  ListNode *list = &state->list_node;
  if (list_contains(list, &handler->list_node)) {
    PBL_LOG_DBG("Event service handler already subscribed");
    return;
  }
  // Add to handlers list
  list_sorted_add(list, &handler->list_node, event_service_comparator, true);

  sys_event_service_client_subscribe(handler);
}

void event_service_client_unsubscribe(EventServiceInfo *handler) {
  EventServiceInfo *state = prv_get_state();
  ListNode *list = &state->list_node;
  if (!list_contains(list, &handler->list_node)) {
    PBL_LOG_DBG("Event service handler not subscribed");
    return;
  }
  sys_event_service_client_unsubscribe(state, handler);
}

void event_service_client_handle_event(PebbleEvent *e) {
  EventServiceInfo *state = prv_get_state();
  const uintptr_t type = e->type;
  // find the first callback
  ListNode *handler = list_find(&state->list_node, event_service_filter, (void *)type);
  while (handler) {
    // find the next callback before we call the current one, because the CB may alter the list
    ListNode *next_handler = list_find_next(handler, event_service_filter, false, (void *)type);
    do_handle((EventServiceInfo *)handler, e);
    handler = next_handler;
  }

  sys_event_service_cleanup(e);
}
