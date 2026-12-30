/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>

#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/logging/logging.h>
#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/activity/health_events.h>
#include <pebble/services/activity/health_permission.h>
#include <pebble/syscalls.h>

PBL_LOG_MODULE_DECLARE(service_activity, CONFIG_SERVICE_ACTIVITY_LOG_LEVEL);

//! Events kept for the subscribers to read; older ones are overwritten
#define HEALTH_EVENTS_NUM 8U

struct prv_entry {
  uint32_t id;
  struct health_event event;
};

PBL_WIRE_USER_CHANNEL_DEFINE(health_event_chan);

static PBL_MUTEX_DEFINE(s_lock);
static struct prv_entry s_entries[HEALTH_EVENTS_NUM];
//! Identifier of the next event; 0 is never used, so a zeroed entry matches nothing
static uint32_t s_next_id = 1U;

void health_events_notify(const struct health_event *event) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  const uint32_t id = s_next_id++;
  if (s_next_id == 0U) {
    s_next_id = 1U;
  }
  s_entries[id % HEALTH_EVENTS_NUM] = (struct prv_entry){
    .id = id,
    .event = *event,
  };
  pbl_mutex_unlock(&s_lock);

  pbl_wire_publish(&health_event_chan, (void *)(uintptr_t)id);
}

int health_events_get(uint32_t id, struct health_event *event) {
  int rv = -ENOENT;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  const struct prv_entry *entry = &s_entries[id % HEALTH_EVENTS_NUM];
  if (entry->id == id) {
    *event = entry->event;
    rv = 0;
  }
  pbl_mutex_unlock(&s_lock);

  if (rv != 0) {
    PBL_LOG_DBG("Health event %" PRIu32 " overwritten before it was read", id);
  }
  return rv;
}

PBL_SYSCALL(int, sys_health_events_get, (VAL, void *, id), (OUT, struct health_event *, event)) {
  // Before anything is copied to the caller
  if (!health_permission_allowed(pebble_task_get_current())) {
    return -EPERM;
  }
  return health_events_get((uint32_t)(uintptr_t)id, event);
}
