/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pbl_test.h>
#include <pebble/applib/tick_timer_service.h>
#include <pebble/applib/tick_timer_service_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/services/tick_timer.h>

// Fake subscribers
//////////////////////////////////////////
static struct pbl_wire_subscriber *s_subscriber;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert_ptr_eq(subscriber->chan, &tick_timer_chan);
  s_subscriber = subscriber;
}

void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert_ptr_eq(subscriber, s_subscriber);
  s_subscriber = nullptr;
}

static void prv_publish_tick(time_t tick_time) {
  pbl_test_assert(s_subscriber != nullptr);
  s_subscriber->fn((void *)(uintptr_t)tick_time, s_subscriber->context);
}

// Task / state plumbing so prv_get_state() resolves to our test state
//////////////////////////////////////////
static TickTimerServiceState s_state;

PebbleTask pebble_task_get_current(void) {
  return PebbleTask_App;
}

bool sys_app_is_watchface(void) {
  return false;
}

TickTimerServiceState *app_state_get_tick_timer_service_state(void) {
  return &s_state;
}

TickTimerServiceState *worker_state_get_tick_timer_service_state(void) {
  return &s_state;
}

TickTimerServiceState *system_applib_get_tick_timer_service_state(void) {
  return &s_state;
}

bool clock_is_24h_style(void) {
  return false;
}

static time_t s_now;

time_t sys_get_time(void) {
  return s_now;
}

static bool s_requested;
static TimeUnits s_requested_units;

void sys_tick_timer_subscribe(TimeUnits units) {
  s_requested = true;
  s_requested_units = units;
}

void sys_tick_timer_unsubscribe(void) {
  s_requested = false;
}

// The call the task schedules to itself for the first tick
static void (*s_scheduled_fn)(void *data);
static void *s_scheduled_data;

void sys_current_process_schedule_callback(void (*async_cb)(void *data), void *ctx) {
  pbl_test_assert(s_scheduled_fn == nullptr);
  s_scheduled_fn = async_cb;
  s_scheduled_data = ctx;
}

static void prv_run_scheduled(void) {
  pbl_test_assert(s_scheduled_fn != nullptr);
  void (*fn)(void *data) = s_scheduled_fn;
  s_scheduled_fn = nullptr;
  fn(s_scheduled_data);
}

// Handler bookkeeping
//////////////////////////////////////////
static int s_ticks;
static TimeUnits s_units_changed;

static void prv_tick_handler(struct pbl_tm *tick_time, TimeUnits units_changed) {
  s_ticks++;
  s_units_changed = units_changed;
}

PBL_TEST_SETUP(tick_timer_service) {
  s_subscriber = nullptr;
  s_requested = false;
  s_requested_units = 0;
  s_scheduled_fn = nullptr;
  s_scheduled_data = nullptr;
  s_ticks = 0;
  s_units_changed = 0;
  // 40 seconds into a minute
  s_now = 1000000;
  tick_timer_service_state_init(&s_state);
}

PBL_TEST(tick_timer_service, first_tick_follows_the_subscription) {
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
  pbl_test_assert(s_subscriber != nullptr);
  pbl_test_assert(s_requested);
  pbl_test_assert_eq(s_requested_units, MINUTE_UNIT);
  // Not from within tick_timer_service_subscribe()
  pbl_test_assert_eq(s_ticks, 0);

  prv_run_scheduled();
  pbl_test_assert_eq(s_ticks, 1);
  pbl_test_assert_eq(s_units_changed, 0);

  prv_publish_tick(s_now + 1);
  pbl_test_assert_eq(s_ticks, 1);
  prv_publish_tick(s_now + 60);
  pbl_test_assert_eq(s_ticks, 2);
  pbl_test_assert((s_units_changed & MINUTE_UNIT) != 0);

  tick_timer_service_unsubscribe();
  pbl_test_assert(s_subscriber == nullptr);
  pbl_test_assert(!s_requested);
}

PBL_TEST(tick_timer_service, first_tick_is_not_repeated) {
  tick_timer_service_subscribe(SECOND_UNIT, prv_tick_handler);

  // A tick gets there before the scheduled call
  prv_publish_tick(s_now);
  pbl_test_assert_eq(s_ticks, 1);
  pbl_test_assert_eq(s_units_changed, 0);

  prv_run_scheduled();
  pbl_test_assert_eq(s_ticks, 1);

  tick_timer_service_unsubscribe();
}

PBL_TEST(tick_timer_service, no_first_tick_once_unsubscribed) {
  tick_timer_service_subscribe(SECOND_UNIT, prv_tick_handler);
  tick_timer_service_unsubscribe();

  prv_run_scheduled();
  pbl_test_assert_eq(s_ticks, 0);
}

PBL_TEST(tick_timer_service, larger_unit_change_ticks) {
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
  prv_run_scheduled();
  pbl_test_assert_eq(s_ticks, 1);

  // Same minute and second, another hour
  prv_publish_tick(s_now + 5 * 3600);
  pbl_test_assert_eq(s_ticks, 2);
  pbl_test_assert_eq(s_units_changed, HOUR_UNIT);

  tick_timer_service_unsubscribe();
}

PBL_TEST(tick_timer_service, smaller_unit_change_does_not_tick) {
  tick_timer_service_subscribe(HOUR_UNIT | DAY_UNIT, prv_tick_handler);
  prv_run_scheduled();
  pbl_test_assert_eq(s_ticks, 1);

  prv_publish_tick(s_now + 60);
  pbl_test_assert_eq(s_ticks, 1);
  prv_publish_tick(s_now + 3600);
  pbl_test_assert_eq(s_ticks, 2);

  tick_timer_service_unsubscribe();
}
