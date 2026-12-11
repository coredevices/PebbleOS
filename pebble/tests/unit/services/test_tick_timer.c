/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>

#include <applib/tick_timer_service.h>
#include <fake_pebble_tasks.h>
#include <fake_work.h>
#include <kernel/events.h>
#include <pbl_test.h>
#include <pebble/services/tick_timer.h>
#include <syscall/syscall.h>

// The App task's queue to KernelMain.
static PebbleEvent s_queue[8];
static int s_queued;

static int s_ticks;
static PebbleTaskBitset s_tick_mask;
static time_t s_now;
static time_t s_tick_time;

bool event_try_put_from_process(PebbleTask task, PebbleEvent *event) {
  pbl_test_assert(s_queued < (int)(sizeof(s_queue) / sizeof(s_queue[0])));
  s_queue[s_queued++] = *event;
  return true;
}

void event_put(PebbleEvent *event) {
  if (event->type == PEBBLE_TICK_EVENT) {
    s_ticks++;
    s_tick_mask = event->task_mask;
    s_tick_time = event->clock_tick.tick_time;
  }
}

time_t pbl_realtime(void) {
  return s_now;
}

void pbl_syscall_fail(void) {
  abort();
}

//! Runs the next queued App request on "KernelMain".
static void prv_run_next_request(void) {
  pbl_test_assert(s_queued > 0);
  PebbleEvent e = s_queue[0];
  s_queued--;
  for (int i = 0; i < s_queued; i++) {
    s_queue[i] = s_queue[i + 1];
  }
  pbl_test_assert_eq(e.type, PEBBLE_CALLBACK_EVENT);
  e.callback.callback(e.callback.data);
}

//! Lets one boundary of @p unit_s seconds pass, and whether it published one tick.
static bool prv_ticks_every(uint32_t unit_s) {
  const int ticks = s_ticks;
  s_now += unit_s;
  fake_wallclock_work_advance(unit_s, 1);
  if (s_ticks == ticks) {
    return false;
  }
  pbl_test_assert_eq(s_ticks, ticks + 1);
  pbl_test_assert_eq(s_tick_mask, 0);
  pbl_test_assert_eq(s_tick_time, s_now);
  return true;
}

static bool prv_ticking_seconds(void) {
  return prv_ticks_every(1);
}

static bool prv_ticking_minutes(void) {
  return prv_ticks_every(60);
}

PBL_TEST_SETUP(tick_timer) {
  s_queued = 0;
  s_ticks = 0;
  s_tick_mask = 0;
  s_now = 1000000;
  s_tick_time = 0;
  stub_pebble_tasks_set_current(PebbleTask_App);
}

PBL_TEST_TEARDOWN(tick_timer) {
  while (s_queued > 0) {
    prv_run_next_request();
  }
  fake_wallclock_work_cleanup();
}

PBL_TEST(tick_timer, first_tick_follows_the_subscription) {
  // The app queues its subscription, then the units request.
  sys_tick_timer_subscribe(MINUTE_UNIT);
  pbl_test_assert_eq(s_ticks, 0);

  tick_timer_add_subscriber(PebbleTask_App);
  prv_run_next_request();
  pbl_test_assert_eq(s_ticks, 1);
  pbl_test_assert_eq(s_tick_mask, (PebbleTaskBitset) ~(1u << PebbleTask_App));
  pbl_test_assert(prv_ticking_minutes());
  pbl_test_assert(!prv_ticking_seconds());

  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_App);
  prv_run_next_request();
  pbl_test_assert(!prv_ticking_minutes());
}

PBL_TEST(tick_timer, resubscribe_keeps_seconds) {
  sys_tick_timer_subscribe(SECOND_UNIT);
  tick_timer_add_subscriber(PebbleTask_App);
  prv_run_next_request();
  pbl_test_assert(prv_ticking_seconds());

  // Unsubscribe and subscribe again before KernelMain drains anything.
  sys_tick_timer_unsubscribe();
  sys_tick_timer_subscribe(SECOND_UNIT);

  prv_run_next_request();
  tick_timer_remove_subscriber(PebbleTask_App);
  tick_timer_add_subscriber(PebbleTask_App);
  prv_run_next_request();
  pbl_test_assert(prv_ticking_seconds());

  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_App);
  prv_run_next_request();
  pbl_test_assert(!prv_ticking_seconds());
}

PBL_TEST(tick_timer, kernel_main_applies_at_once) {
  stub_pebble_tasks_set_current(PebbleTask_KernelMain);
  tick_timer_add_subscriber(PebbleTask_KernelMain);
  sys_tick_timer_subscribe(SECOND_UNIT);
  pbl_test_assert_eq(s_queued, 0);
  pbl_test_assert_eq(s_ticks, 1);
  pbl_test_assert(prv_ticking_seconds());

  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_KernelMain);
  pbl_test_assert(!prv_ticking_seconds());
  pbl_test_assert(!prv_ticking_minutes());
}

PBL_TEST(tick_timer, ticks_on_each_boundary) {
  stub_pebble_tasks_set_current(PebbleTask_KernelMain);
  tick_timer_add_subscriber(PebbleTask_KernelMain);
  sys_tick_timer_subscribe(SECOND_UNIT | MINUTE_UNIT);
  for (int i = 0; i < 3; i++) {
    pbl_test_assert(prv_ticking_seconds());
  }
  pbl_test_assert(!prv_ticking_minutes());

  sys_tick_timer_subscribe(MINUTE_UNIT);
  pbl_test_assert(!prv_ticking_seconds());
  for (int i = 0; i < 3; i++) {
    pbl_test_assert(prv_ticking_minutes());
  }

  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_KernelMain);
  pbl_test_assert(!prv_ticking_seconds());
  pbl_test_assert(!prv_ticking_minutes());
}
