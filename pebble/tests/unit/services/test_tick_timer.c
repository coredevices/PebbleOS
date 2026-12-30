/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <stdlib.h>

#include <pbl/analytics/analytics.h>

#include <fake_pebble_tasks.h>
#include <fake_work.h>
#include <pbl_test.h>
#include <pebble/applib/tick_timer_service.h>
#include <pebble/services/tick_timer.h>
#include <pebble/syscalls.h>

static int s_ticks;
static time_t s_now;
static time_t s_tick_time;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  pbl_test_assert_ptr_eq(subscribers, &tick_timer_chan);
  s_ticks++;
  s_tick_time = (time_t)(uintptr_t)data;
}

time_t pbl_realtime(void) {
  return s_now;
}

static bool s_watchface_running;

bool app_manager_is_watchface_running(void) {
  return s_watchface_running;
}

static int s_second_subscribed;

void sys_pbl_analytics_set_unsigned(enum pbl_analytics_key key, uint32_t value) {
  pbl_test_assert_eq(key, PBL_ANALYTICS_KEY(app_tick_timer_second_subscribed));
  s_second_subscribed = (int)value;
}

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_collector, analytics);

//! What a heartbeat reports, each starting from cleared metrics.
static int prv_heartbeat(void) {
  s_second_subscribed = 0;
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_collector, analytics, c) {
    c->collect();
  }
  return s_second_subscribed;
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
  s_ticks = 0;
  s_now = 1000000;
  s_tick_time = 0;
  s_watchface_running = false;
  stub_pebble_tasks_set_current(PebbleTask_App);
}

PBL_TEST_TEARDOWN(tick_timer) {
  fake_wallclock_work_cleanup();
}

PBL_TEST(tick_timer, ticks_every_minute_while_subscribed) {
  tick_timer_add_subscriber(PebbleTask_App);
  sys_tick_timer_subscribe(MINUTE_UNIT);
  pbl_test_assert(prv_ticking_minutes());
  pbl_test_assert(!prv_ticking_seconds());

  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_App);
  pbl_test_assert(!prv_ticking_minutes());
}

PBL_TEST(tick_timer, seconds_stop_with_the_process) {
  tick_timer_add_subscriber(PebbleTask_App);
  sys_tick_timer_subscribe(SECOND_UNIT);
  pbl_test_assert(prv_ticking_seconds());

  // A process that exits without unsubscribing: the next one may subscribe before Main learns
  // that this one is gone, so the subscriber stays
  tick_timer_process_cleanup(PebbleTask_App);
  pbl_test_assert(!prv_ticking_seconds());
  pbl_test_assert(prv_ticking_minutes());

  tick_timer_remove_subscriber(PebbleTask_App);
  pbl_test_assert(!prv_ticking_minutes());
}

PBL_TEST(tick_timer, resubscribe_keeps_seconds) {
  tick_timer_add_subscriber(PebbleTask_App);
  sys_tick_timer_subscribe(SECOND_UNIT);
  pbl_test_assert(prv_ticking_seconds());

  // Unsubscribe and subscribe again before Main learns of either
  sys_tick_timer_unsubscribe();
  sys_tick_timer_subscribe(SECOND_UNIT);
  tick_timer_remove_subscriber(PebbleTask_App);
  tick_timer_add_subscriber(PebbleTask_App);
  pbl_test_assert(prv_ticking_seconds());

  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_App);
  pbl_test_assert(!prv_ticking_seconds());
}

PBL_TEST(tick_timer, any_task_asking_for_seconds_ticks_seconds) {
  tick_timer_add_subscriber(PebbleTask_App);
  sys_tick_timer_subscribe(MINUTE_UNIT);
  stub_pebble_tasks_set_current(PebbleTask_Main);
  tick_timer_add_subscriber(PebbleTask_Main);
  sys_tick_timer_subscribe(SECOND_UNIT);
  pbl_test_assert(prv_ticking_seconds());

  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_Main);
  pbl_test_assert(!prv_ticking_seconds());
  pbl_test_assert(prv_ticking_minutes());

  stub_pebble_tasks_set_current(PebbleTask_App);
  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_App);
}

PBL_TEST(tick_timer, ticks_on_each_boundary) {
  stub_pebble_tasks_set_current(PebbleTask_Main);
  tick_timer_add_subscriber(PebbleTask_Main);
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
  tick_timer_remove_subscriber(PebbleTask_Main);
  pbl_test_assert(!prv_ticking_seconds());
  pbl_test_assert(!prv_ticking_minutes());
}

PBL_TEST(tick_timer, analytics_report_a_watchface_ticking_seconds) {
  s_watchface_running = true;
  tick_timer_add_subscriber(PebbleTask_App);
  sys_tick_timer_subscribe(MINUTE_UNIT);
  pbl_test_assert_eq(prv_heartbeat(), 0);

  // On every heartbeat, not only the one after it subscribed
  sys_tick_timer_subscribe(SECOND_UNIT);
  pbl_test_assert_eq(prv_heartbeat(), 1);
  pbl_test_assert_eq(prv_heartbeat(), 1);

  // The next watchface does not inherit it from one that exits without unsubscribing
  tick_timer_process_cleanup(PebbleTask_App);
  pbl_test_assert_eq(prv_heartbeat(), 0);
  tick_timer_remove_subscriber(PebbleTask_App);
}

PBL_TEST(tick_timer, analytics_only_report_watchfaces) {
  tick_timer_add_subscriber(PebbleTask_App);
  sys_tick_timer_subscribe(SECOND_UNIT);
  pbl_test_assert_eq(prv_heartbeat(), 0);
  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_App);

  s_watchface_running = true;
  stub_pebble_tasks_set_current(PebbleTask_Main);
  tick_timer_add_subscriber(PebbleTask_Main);
  sys_tick_timer_subscribe(SECOND_UNIT);
  pbl_test_assert_eq(prv_heartbeat(), 0);
  sys_tick_timer_unsubscribe();
  tick_timer_remove_subscriber(PebbleTask_Main);
}
