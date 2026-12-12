/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdint.h>

#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/observers/observers.h>
#include <pebble/services/activity/health_events.h>
#include <pebble/services/activity/health_permission.h>

PBL_LOG_MODULE_DECLARE(service_activity, CONFIG_SERVICE_ACTIVITY_LOG_LEVEL);

//! Events kept for the observers to read; older ones are overwritten
#define HEALTH_EVENTS_NUM 8U

struct prv_entry {
  uint32_t id;
  //! Tasks the event is for
  PebbleTaskBitset tasks;
  struct health_event event;
};

OBSERVERS_DEFINE(health_event_observers);

static PBL_MUTEX_DEFINE(s_lock);
static struct prv_entry s_entries[HEALTH_EVENTS_NUM];
//! Identifier of the next event; 0 is never used, so a zeroed entry matches nothing
static uint32_t s_next_id = 1U;

static void prv_notify(const struct health_event *event, PebbleTaskBitset tasks) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  const uint32_t id = s_next_id++;
  if (s_next_id == 0U) {
    s_next_id = 1U;
  }
  s_entries[id % HEALTH_EVENTS_NUM] = (struct prv_entry){
    .id = id,
    .tasks = tasks,
    .event = *event,
  };
  pbl_mutex_unlock(&s_lock);

  observers_notify(&health_event_observers, (void *)(uintptr_t)id);
}

void health_events_notify(const struct health_event *event) {
  prv_notify(event, (PebbleTaskBitset)~0U);
}

PBL_SYSCALL(bool, sys_health_events_get, (VAL, void *, id), (OUT, struct health_event *, event)) {
  const PebbleTask task = pebble_task_get_current();
  const uint32_t want = (uint32_t)(uintptr_t)id;
  bool found = false;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  const struct prv_entry *entry = &s_entries[want % HEALTH_EVENTS_NUM];
  if ((entry->id == want) && (entry->tasks & (1U << task))) {
    *event = entry->event;
    found = true;
  } else if (entry->id != want) {
    PBL_LOG_WRN("Health event %" PRIu32 " overwritten before %s read it", want,
                pebble_task_get_name(task));
  }
  pbl_mutex_unlock(&s_lock);

  return found && health_permission_allowed(task);
}

PBL_SYSCALL(void, sys_health_events_significant_update) {
  const struct health_event event = {
    .type = HealthEventSignificantUpdate,
    .data.significant_update = {.day_id = 0},
  };
  prv_notify(&event, (PebbleTaskBitset)(1U << pebble_task_get_current()));
}
