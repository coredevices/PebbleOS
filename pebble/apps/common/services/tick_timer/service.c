/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/wire/wire.h>

#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_domains.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/tick_timer.h>
#include <pebble/syscalls.h>

PBL_LOG_MODULE_DEFINE(service_tick_timer, CONFIG_SERVICE_TICK_TIMER_LOG_LEVEL);

static PBL_MUTEX_DEFINE(s_mutex);
static uint16_t s_num_subscribers;
static PebbleTaskBitset s_second_tasks;
static struct pbl_wallclock_work *s_active_timer;

static void prv_subscribers_changed(const struct pbl_wire_domain *domain, bool subscribed) {
  const PebbleTask task = pebble_task_for_wire_domain(domain);
  if (subscribed) {
    tick_timer_add_subscriber(task);
  } else {
    tick_timer_remove_subscriber(task);
  }
}

PBL_WIRE_USER_CHANNEL_DEFINE_TRACKED(tick_timer_chan, prv_subscribers_changed, &main_workq);

void tick_timer_notify(void) {
  pbl_wire_publish(&tick_timer_chan, (void *)(uintptr_t)pbl_realtime());
}

static void timer_tick_event_publisher(struct pbl_work *work) {
  tick_timer_notify();
}

static struct pbl_wallclock_work s_second_timer_info;
static struct pbl_wallclock_work s_minute_timer_info;

static void prv_update_timer_locked(void) {
  static bool s_initialized;
  if (!s_initialized) {
    pbl_wallclock_work_init(&s_second_timer_info, timer_tick_event_publisher);
    pbl_wallclock_work_init(&s_minute_timer_info, timer_tick_event_publisher);
    s_initialized = true;
  }

  struct pbl_wallclock_work *timer = nullptr;
  if (s_num_subscribers > 0) {
    timer = (s_second_tasks != 0) ? &s_second_timer_info : &s_minute_timer_info;
  }
  if (timer == s_active_timer) {
    return;
  }

  if (s_active_timer) {
    pbl_wallclock_work_stop(s_active_timer);
  }
  if (timer == &s_second_timer_info) {
    PBL_LOG_DBG("ticking every second");
    pbl_wallclock_work_start(&pbl_sys_workq_high, timer, 1, 1);
  } else if (timer == &s_minute_timer_info) {
    PBL_LOG_DBG("ticking every minute");
    pbl_wallclock_work_start(&pbl_sys_workq_high, timer, 60, 1);
  } else {
    PBL_LOG_DBG("stopping tick timer");
  }
  s_active_timer = timer;
}

void tick_timer_set_second_ticks(PebbleTask task, bool second_ticks) {
  const PebbleTaskBitset task_bit = (PebbleTaskBitset)(1u << task);

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (second_ticks) {
    s_second_tasks |= task_bit;
  } else {
    s_second_tasks &= (PebbleTaskBitset)~task_bit;
  }
  prv_update_timer_locked();
  pbl_mutex_unlock(&s_mutex);
}

void tick_timer_add_subscriber(PebbleTask task) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  ++s_num_subscribers;
  prv_update_timer_locked();
  pbl_mutex_unlock(&s_mutex);
}

void tick_timer_remove_subscriber(PebbleTask task) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  PBL_ASSERTN(s_num_subscribers > 0);
  --s_num_subscribers;
  prv_update_timer_locked();
  pbl_mutex_unlock(&s_mutex);
}

void tick_timer_process_cleanup(PebbleTask task) {
  tick_timer_set_second_ticks(task, false);
}

// Metrics are cleared after each heartbeat, and a watchface may exit without unsubscribing
static void prv_collect_second_ticks(void) {
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  const bool app_second_ticks = (s_second_tasks & (1u << PebbleTask_App)) != 0;
  pbl_mutex_unlock(&s_mutex);

  PBL_ANALYTICS_SET_UNSIGNED(app_tick_timer_second_subscribed,
                             app_second_ticks && app_manager_is_watchface_running());
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_second_ticks);

PBL_SYSCALL(void, sys_tick_timer_subscribe, (VAL, TimeUnits, units)) {
  tick_timer_set_second_ticks(pebble_task_get_current(), (units & SECOND_UNIT) != 0);
}

PBL_SYSCALL(void, sys_tick_timer_unsubscribe) {
  tick_timer_set_second_ticks(pebble_task_get_current(), false);
}
