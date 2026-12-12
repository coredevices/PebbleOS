/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl_test.h>
#include <pebble/applib/touch_service.h>
#include <pebble/applib/touch_service_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/observers/observers.h>
#include <pebble/services/touch/touch.h>

// Stubs

struct observers touch_observers;

// Fake observers
//////////////////////////////////////////
static int s_subscribe_count;
static int s_unsubscribe_count;
static struct observer *s_observer;

void observer_add(struct observer *observer) {
  pbl_test_assert_ptr_eq(observer->observers, &touch_observers);
  s_subscribe_count++;
  s_observer = observer;
}

void observer_remove(struct observer *observer) {
  s_unsubscribe_count++;
  pbl_test_assert_ptr_eq(observer, s_observer);
  s_observer = nullptr;
}

// Task / state plumbing so prv_get_state() resolves to our test state
//////////////////////////////////////////
static TouchServiceState s_state;

static PebbleTask s_current_task = PebbleTask_App;
PebbleTask pebble_task_get_current(void) {
  return s_current_task;
}

bool sys_app_is_watchface(void) {
  return false;
}

TouchServiceState *app_state_get_touch_service_state(void) {
  return &s_state;
}

TouchServiceState *system_applib_get_touch_service_state(void) {
  return &s_state;
}

static int s_touch_reset_count;
void sys_touch_reset(void) {
  s_touch_reset_count++;
}

static bool s_raw_subscribed;
void sys_touch_set_raw_subscribed(bool subscribed) {
  s_raw_subscribed = subscribed;
}

bool sys_touch_service_is_enabled(void) {
  return true;
}

void app_touch_nav_set_participating(bool enable) {
  (void)enable;
}

// Handler bookkeeping
//////////////////////////////////////////
typedef struct HandlerRecord {
  int calls;
  TouchEvent last_event;
  void *last_context;
} HandlerRecord;

static HandlerRecord s_system_rec;
static HandlerRecord s_raw_rec;

static int s_system_marker;
static int s_raw_marker;

static void prv_system_handler(const TouchEvent *event, void *context) {
  s_system_rec.calls++;
  s_system_rec.last_event = *event;
  s_system_rec.last_context = context;
}

static void prv_raw_handler(const TouchEvent *event, void *context) {
  s_raw_rec.calls++;
  s_raw_rec.last_event = *event;
  s_raw_rec.last_context = context;
}

// Ordering probes: record the global sequence position at which each fires.
static int s_seq;
static int s_system_seq;
static int s_raw_seq;

static void prv_order_system_handler(const TouchEvent *event, void *context) {
  s_system_seq = ++s_seq;
}

static void prv_order_raw_handler(const TouchEvent *event, void *context) {
  s_raw_seq = ++s_seq;
}

static void prv_deliver_touch_masked(TouchEventType type, int16_t x, int16_t y, bool app_masked) {
  pbl_test_assert(s_observer != nullptr);
  const TouchEvent e = {
    .type = type,
    .x = x,
    .y = y,
  };
  s_observer->fn(touch_event_pack(&e, app_masked), s_observer->context);
}

static void prv_deliver_touch(TouchEventType type, int16_t x, int16_t y) {
  prv_deliver_touch_masked(type, x, y, false);
}

// setup / teardown
//////////////////////////////////////////
PBL_TEST_SETUP(touch_service) {
  s_subscribe_count = 0;
  s_unsubscribe_count = 0;
  s_observer = nullptr;
  s_current_task = PebbleTask_App;
  s_touch_reset_count = 0;
  s_system_rec = (HandlerRecord){};
  s_raw_rec = (HandlerRecord){};
  touch_service_state_init(&s_state);
}

PBL_TEST_TEARDOWN(touch_service) {
}

// tests
//////////////////////////////////////////

// 1. Both slots receive one event, each with its own context.
PBL_TEST(touch_service, both_slots_receive_event) {
  touch_service_set_system_handler(prv_system_handler, &s_system_marker);
  touch_service_subscribe(prv_raw_handler, &s_raw_marker);

  prv_deliver_touch(TouchEvent_Touchdown, 12, 34);

  pbl_test_assert_eq(s_system_rec.calls, 1);
  pbl_test_assert_eq(s_raw_rec.calls, 1);
  pbl_test_assert_ptr_eq(s_system_rec.last_context, &s_system_marker);
  pbl_test_assert_ptr_eq(s_raw_rec.last_context, &s_raw_marker);
  pbl_test_assert_eq(s_system_rec.last_event.x, 12);
  pbl_test_assert_eq(s_raw_rec.last_event.y, 34);
}

// System handler runs before the raw handler.
PBL_TEST(touch_service, system_runs_before_raw) {
  s_seq = 0;
  s_system_seq = 0;
  s_raw_seq = 0;

  touch_service_set_system_handler(prv_order_system_handler, &s_system_marker);
  touch_service_subscribe(prv_order_raw_handler, &s_raw_marker);
  prv_deliver_touch(TouchEvent_Liftoff, 1, 2);

  pbl_test_assert(s_system_seq > 0);
  pbl_test_assert(s_raw_seq > 0);
  pbl_test_assert(s_system_seq < s_raw_seq);
}

// 2. App subscribe/unsubscribe does not touch the system slot and vice-versa.
PBL_TEST(touch_service, slots_are_independent) {
  touch_service_set_system_handler(prv_system_handler, &s_system_marker);
  touch_service_subscribe(prv_raw_handler, &s_raw_marker);

  // Unsubscribing the app clears only the raw slot.
  touch_service_unsubscribe();
  pbl_test_assert(s_state.raw_handler == nullptr);
  pbl_test_assert(s_state.system_handler == prv_system_handler);

  // A delivered event now reaches only the system slot.
  prv_deliver_touch(TouchEvent_Touchdown, 5, 6);
  pbl_test_assert_eq(s_system_rec.calls, 1);
  pbl_test_assert_eq(s_raw_rec.calls, 0);

  // Re-subscribe the app, then clear the system slot: the raw slot survives.
  touch_service_subscribe(prv_raw_handler, &s_raw_marker);
  touch_service_set_system_handler(nullptr, nullptr);
  pbl_test_assert(s_state.system_handler == nullptr);
  pbl_test_assert(s_state.raw_handler == prv_raw_handler);

  prv_deliver_touch(TouchEvent_Touchdown, 7, 8);
  pbl_test_assert_eq(s_system_rec.calls, 1); // unchanged
  pbl_test_assert_eq(s_raw_rec.calls, 1);
}

// 3. The observer is added once and the refcount doesn't leak.
PBL_TEST(touch_service, subscription_created_once) {
  // First occupied slot subscribes.
  touch_service_set_system_handler(prv_system_handler, &s_system_marker);
  pbl_test_assert_eq(s_subscribe_count, 1);
  pbl_test_assert_eq(s_unsubscribe_count, 0);

  // Second slot does not re-subscribe.
  touch_service_subscribe(prv_raw_handler, &s_raw_marker);
  pbl_test_assert_eq(s_subscribe_count, 1);
  pbl_test_assert_eq(s_unsubscribe_count, 0);

  // Dropping one slot keeps the shared subscription alive.
  touch_service_unsubscribe();
  pbl_test_assert_eq(s_subscribe_count, 1);
  pbl_test_assert_eq(s_unsubscribe_count, 0);
  pbl_test_assert(s_state.subscribed);

  // Dropping the last slot unsubscribes exactly once.
  touch_service_set_system_handler(nullptr, nullptr);
  pbl_test_assert_eq(s_subscribe_count, 1);
  pbl_test_assert_eq(s_unsubscribe_count, 1);
  pbl_test_assert(!s_state.subscribed);

  // Re-occupying subscribes again (no leak of the previous cycle).
  touch_service_subscribe(prv_raw_handler, &s_raw_marker);
  pbl_test_assert_eq(s_subscribe_count, 2);
  pbl_test_assert_eq(s_unsubscribe_count, 1);
}

// touch_service_unsubscribe with only the system slot occupied is a no-op on
// the subscription and never clears the system slot.
PBL_TEST(touch_service, unsubscribe_keeps_system_slot) {
  touch_service_set_system_handler(prv_system_handler, &s_system_marker);
  pbl_test_assert_eq(s_subscribe_count, 1);

  touch_service_unsubscribe();
  pbl_test_assert(s_state.system_handler == prv_system_handler);
  pbl_test_assert(s_state.subscribed);
  pbl_test_assert_eq(s_unsubscribe_count, 0);
}

// A touch kept from the app reaches neither app slot, but still reaches Main.
PBL_TEST(touch_service, app_masked_touch) {
  touch_service_set_system_handler(prv_system_handler, &s_system_marker);
  touch_service_subscribe(prv_raw_handler, &s_raw_marker);

  prv_deliver_touch_masked(TouchEvent_Touchdown, 3, 4, true);
  pbl_test_assert_eq(s_system_rec.calls, 0);
  pbl_test_assert_eq(s_raw_rec.calls, 0);

  s_current_task = PebbleTask_Main;
  prv_deliver_touch_masked(TouchEvent_Touchdown, 3, 4, true);
  pbl_test_assert_eq(s_system_rec.calls, 1);
  pbl_test_assert_eq(s_raw_rec.calls, 1);
  pbl_test_assert_eq(s_system_rec.last_event.x, 3);
}
