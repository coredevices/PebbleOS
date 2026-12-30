/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include <pbl/drivers/input/touch.h>
#include <pbl/kernel/malloc.h>
#include <pbl/wire/wire.h>

#include <pbl_test.h>
#include <pebble/applib/platform.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_domains.h>
#include <pebble/graphics/ui/touch_event.h>
#include <pebble/services/touch/touch.h>
#include <pebble/services/touch/touch_session.h>

//! Fake domains, one per task
static struct pbl_wire_domain s_task_domains[NumPebbleTask];

struct pbl_wire_domain *pebble_task_wire_domain(PebbleTask task) {
  return &s_task_domains[task];
}

PebbleTask pebble_task_for_wire_domain(const struct pbl_wire_domain *domain) {
  return (PebbleTask)(domain - s_task_domains);
}

// Stubs

void pbl_free(void *p) {
}

// Declared in pebble/syscalls.h; in the test build PBL_SYSCALL is a plain function.
void sys_touch_set_raw_subscribed(bool subscribed);

// sys_touch_set_raw_subscribed marks the calling task; make it settable.
static PebbleTask s_current_task = PebbleTask_App;
PebbleTask pebble_task_get_current(void) {
  return s_current_task;
}

// Touches and gestures the service published, in order.
static int s_touch_count;
static TouchEvent s_last_touch;
static int s_gesture_count;
static GestureEvent s_last_gesture;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers == &touch_raw_chan) {
    s_touch_count++;
    s_last_touch = touch_event_unpack(data);
  } else if (subscribers == &touch_gesture_chan) {
    s_gesture_count++;
    s_last_gesture = gesture_event_unpack(data);
  }
}

static int prv_event_count(void) {
  return s_touch_count + s_gesture_count;
}

static void prv_reset_event_count(void) {
  s_touch_count = 0;
  s_gesture_count = 0;
}

// Wire tells the service when a task subscribes to touches or stops.
static void prv_set_subscribed(PebbleTask task, bool subscribed) {
  touch_chan.changed(pebble_task_wire_domain(task), subscribed);
}

static void prv_subscribe(PebbleTask task) {
  prv_set_subscribed(task, true);
}

static void prv_unsubscribe(PebbleTask task) {
  prv_set_subscribed(task, false);
}

static int s_session_arm_count;
static TouchSessionArmSource s_last_arm_source;

void touch_session_arm(TouchSessionArmSource source) {
  s_session_arm_count++;
  s_last_arm_source = source;
}

// touch.c hands the arm to Main because touch_session is Main-only. Run it inline so
// the test observes the arm in the same order the event loop would.
void main_work_call(pbl_work_call_fn_t callback, void *data) {
  callback(data);
}

static int s_touch_sensor_enable_count;
static int s_touch_sensor_disable_count;
static bool s_touch_sensor_enabled;

const struct pbl_touch *const TOUCH = nullptr;

const struct pbl_touch_props *pbl_touch_get_props(const struct pbl_touch *touch) {
  static const struct pbl_touch_props s_props;

  return &s_props;
}

int pbl_touch_enable(const struct pbl_touch *touch) {
  s_touch_sensor_enable_count++;
  s_touch_sensor_enabled = true;
  return 0;
}

int pbl_touch_disable(const struct pbl_touch *touch) {
  s_touch_sensor_disable_count++;
  s_touch_sensor_enabled = false;
  return 0;
}

// setup and teardown
PBL_TEST_SETUP(touch) {
  prv_reset_event_count();
  s_last_touch = (TouchEvent){};
  s_last_gesture = (GestureEvent){};
  s_touch_sensor_enable_count = 0;
  s_touch_sensor_disable_count = 0;
  s_touch_sensor_enabled = false;
  s_session_arm_count = 0;
  touch_reset();
  // Make sure the global kill switch is reset between tests — it's a module
  // static in touch.c and a failed test could otherwise leak its state.
  touch_service_set_globally_enabled(true);
  touch_service_set_locked(false);
  // Nav pref is a module static too; default it off between tests.
  touch_set_nav_enabled(false);
  // The raw-slot mark is a module static; clear the App task's bit between tests.
  s_current_task = PebbleTask_App;
  sys_touch_set_raw_subscribed(false);
}

PBL_TEST_TEARDOWN(touch) {
}

static void prv_assert_touch_event(TouchEventType type, int16_t x, int16_t y) {
  pbl_test_assert(s_touch_count > 0);
  pbl_test_assert_eq(s_last_touch.type, type);
  pbl_test_assert_eq(s_last_touch.x, x);
  pbl_test_assert_eq(s_last_touch.y, y);
}

// tests
PBL_TEST(touch, touchdown) {
  touch_handle_update(TouchState_FingerDown, 15, 100);
  pbl_test_assert_eq(prv_event_count(), 1);
  prv_assert_touch_event(TouchEvent_Touchdown, 15, 100);
}

PBL_TEST(touch, liftoff) {
  touch_handle_update(TouchState_FingerDown, 15, 100);
  touch_handle_update(TouchState_FingerUp, 20, 120);
  pbl_test_assert_eq(prv_event_count(), 2);
  prv_assert_touch_event(TouchEvent_Liftoff, 20, 120);
}

PBL_TEST(touch, position_update) {
  touch_handle_update(TouchState_FingerDown, 10, 10);
  touch_handle_update(TouchState_FingerDown, 13, 13);
  pbl_test_assert_eq(prv_event_count(), 2);
  prv_assert_touch_event(TouchEvent_PositionUpdate, 13, 13);

  touch_handle_update(TouchState_FingerDown, 18, 5);
  pbl_test_assert_eq(prv_event_count(), 3);
  prv_assert_touch_event(TouchEvent_PositionUpdate, 18, 5);
}

PBL_TEST(touch, position_stationary) {
  touch_handle_update(TouchState_FingerDown, 10, 10);
  prv_reset_event_count();
  // No event generated when position is unchanged
  touch_handle_update(TouchState_FingerDown, 10, 10);
  pbl_test_assert_eq(prv_event_count(), 0);
}

PBL_TEST(touch, no_event_when_idle) {
  // Liftoff while already up produces no event
  touch_handle_update(TouchState_FingerUp, 0, 0);
  pbl_test_assert_eq(prv_event_count(), 0);
}

PBL_TEST(touch, reset_clears_state) {
  touch_handle_update(TouchState_FingerDown, 10, 10);
  touch_reset();
  prv_reset_event_count();

  // After reset, a FingerDown update should emit a Touchdown (not PositionUpdate)
  touch_handle_update(TouchState_FingerDown, 50, 50);
  pbl_test_assert_eq(prv_event_count(), 1);
  prv_assert_touch_event(TouchEvent_Touchdown, 50, 50);
}

PBL_TEST(touch, subscriber_enables_sensor) {
  pbl_test_assert(touch_chan.changed != nullptr);

  prv_set_subscribed(PebbleTask_App, true);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);
  pbl_test_assert(s_touch_sensor_enabled);

  // Additional subscribers don't re-enable the sensor
  prv_set_subscribed(PebbleTask_Main, true);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);

  // Sensor stays enabled until the last subscriber leaves
  prv_set_subscribed(PebbleTask_App, false);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 0);
  pbl_test_assert(s_touch_sensor_enabled);

  prv_set_subscribed(PebbleTask_Main, false);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 1);
  pbl_test_assert(!s_touch_sensor_enabled);
}

PBL_TEST(touch, backlight_toggles_sensor) {
  touch_set_backlight_enabled(true);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);
  pbl_test_assert(s_touch_sensor_enabled);

  // Idempotent: enabling again is a no-op
  touch_set_backlight_enabled(true);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);

  touch_set_backlight_enabled(false);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 1);
  pbl_test_assert(!s_touch_sensor_enabled);

  // Idempotent: disabling again is a no-op
  touch_set_backlight_enabled(false);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 1);
}

PBL_TEST(touch, backlight_and_app_share_sensor) {
  touch_set_backlight_enabled(true);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);

  // App subscription while backlight already holds the sensor: no extra enable
  prv_subscribe(PebbleTask_App);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);

  // Dropping the backlight while an app subscriber remains keeps the sensor on
  touch_set_backlight_enabled(false);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 0);
  pbl_test_assert(s_touch_sensor_enabled);

  prv_unsubscribe(PebbleTask_App);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 1);
  pbl_test_assert(!s_touch_sensor_enabled);
}

PBL_TEST(touch, has_app_subscribers_app) {
  pbl_test_assert(!touch_has_app_subscribers());

  // Only the explicit raw-slot mark (touch_service_subscribe) counts.
  sys_touch_set_raw_subscribed(true);
  pbl_test_assert(touch_has_app_subscribers());

  sys_touch_set_raw_subscribed(false);
  pbl_test_assert(!touch_has_app_subscribers());
}

PBL_TEST(touch, has_app_subscribers_ignores_shared_subscriptions) {
  // The nav twins' system-slot handlers subscribe through the same per-task
  // subscription as raw handlers; those subscriptions must NOT
  // read as app subscribers, or wake-on-every-touch comes back with menu
  // gestures off.
  prv_subscribe(PebbleTask_Main); // modal twin
  prv_subscribe(PebbleTask_App);  // app twin
  pbl_test_assert(!touch_has_app_subscribers());
  prv_unsubscribe(PebbleTask_App);
  prv_unsubscribe(PebbleTask_Main);
}

PBL_TEST(touch, has_app_subscribers_cleared_on_subscription_death) {
  // A dead app cannot unsubscribe: when its shared subscription is torn down
  // (subscribers task cleanup), the raw-slot mark must be dropped with it.
  sys_touch_set_raw_subscribed(true);
  prv_subscribe(PebbleTask_App);
  pbl_test_assert(touch_has_app_subscribers());

  prv_unsubscribe(PebbleTask_App);
  pbl_test_assert(!touch_has_app_subscribers());
}

PBL_TEST(touch, process_cleanup_drops_app_state) {
  // The next app may subscribe before wire reports this one's subscription gone
  sys_touch_set_raw_subscribed(true);
  touch_set_app_nav_active(true);
  prv_subscribe(PebbleTask_App);

  touch_process_cleanup(PebbleTask_App);
  pbl_test_assert(!touch_has_app_subscribers());
  pbl_test_assert(!touch_app_nav_active());
  pbl_test_assert(s_touch_sensor_enabled);

  prv_unsubscribe(PebbleTask_App);
}

PBL_TEST(touch, has_app_subscribers_backlight) {
  // The backlight subscription must not register as an app subscriber: the
  // event loop uses touch_has_app_subscribers() as an override that fires the
  // backlight on any gesture, so counting the backlight's own subscription
  // would defeat the wake-gesture filter.
  pbl_test_assert(!touch_has_app_subscribers());

  touch_set_backlight_enabled(true);
  pbl_test_assert(!touch_has_app_subscribers());

  // With an app also subscribed, the call reflects the app, regardless of the
  // backlight subscription state.
  sys_touch_set_raw_subscribed(true);
  pbl_test_assert(touch_has_app_subscribers());

  touch_set_backlight_enabled(false);
  pbl_test_assert(touch_has_app_subscribers());

  sys_touch_set_raw_subscribed(false);
  pbl_test_assert(!touch_has_app_subscribers());
}

PBL_TEST(touch, has_app_subscribers_nav) {
  // Nav off + only the backlight hold: the backlight subscription must not
  // register as an app subscriber.
  touch_set_backlight_enabled(true);
  pbl_test_assert(!touch_has_app_subscribers());

  // The nav gate must NOT read as an app subscriber: the event loop composes
  // nav state into its backlight decision itself (focus-aware), so a
  // third-party app that never subscribed gets no touchdown light even with
  // system nav on.
  touch_set_nav_enabled(true);
  pbl_test_assert(!touch_has_app_subscribers());
  touch_set_nav_enabled(false);

  // Same for the app twin flag and the nav system hold.
  touch_set_app_nav_active(true);
  pbl_test_assert(!touch_has_app_subscribers());
  touch_set_app_nav_active(false);
  touch_set_system_hold(true);
  pbl_test_assert(!touch_has_app_subscribers());
  touch_set_system_hold(false);

  // A real raw subscriber → true.
  sys_touch_set_raw_subscribed(true);
  pbl_test_assert(touch_has_app_subscribers());

  sys_touch_set_raw_subscribed(false);
  touch_set_backlight_enabled(false);
}

PBL_TEST(touch, system_hold_holds_sensor) {
  // The permanent hold powers the sensor directly, without a subscription.
  touch_set_system_hold(true);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);
  pbl_test_assert(s_touch_sensor_enabled);

  // Idempotent: holding again is a no-op.
  touch_set_system_hold(true);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);

  touch_set_system_hold(false);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 1);
  pbl_test_assert(!s_touch_sensor_enabled);

  // Idempotent: releasing again is a no-op.
  touch_set_system_hold(false);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 1);
}

PBL_TEST(touch, globally_enabled_default_true) {
  // Default state after init is enabled; no setter call required.
  pbl_test_assert(touch_service_is_globally_enabled());
}

PBL_TEST(touch, global_disable_drops_events) {
  touch_service_set_globally_enabled(false);
  touch_handle_update(TouchState_FingerDown, 10, 20);
  pbl_test_assert_eq(prv_event_count(), 0);

  touch_handle_update(TouchState_FingerUp, 10, 20);
  pbl_test_assert_eq(prv_event_count(), 0);

  touch_service_set_globally_enabled(true);
}

PBL_TEST(touch, global_disable_powers_down_sensor) {
  // Subscriber brings the sensor up.
  prv_subscribe(PebbleTask_App);
  pbl_test_assert(s_touch_sensor_enabled);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);

  // Disabling globally powers the sensor down even though a subscriber remains.
  touch_service_set_globally_enabled(false);
  pbl_test_assert(!s_touch_sensor_enabled);
  pbl_test_assert_eq(s_touch_sensor_disable_count, 1);

  // Re-enabling brings it back up for the existing subscriber.
  touch_service_set_globally_enabled(true);
  pbl_test_assert(s_touch_sensor_enabled);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 2);

  prv_unsubscribe(PebbleTask_App);
}

PBL_TEST(touch, lock_turns_touch_off) {
  prv_subscribe(PebbleTask_App);
  touch_handle_update(TouchState_FingerDown, 10, 20);
  prv_reset_event_count();

  // The finger down is lifted, the sensor powered down and events dropped
  touch_service_set_locked(true);
  pbl_test_assert(!touch_service_is_globally_enabled());
  pbl_test_assert(!s_touch_sensor_enabled);
  pbl_test_assert_eq(prv_event_count(), 1);
  pbl_test_assert_eq(s_last_touch.type, TouchEvent_Liftoff);
  touch_handle_update(TouchState_FingerDown, 10, 20);
  touch_handle_gesture(TouchGesture_Tap, 10, 20);
  pbl_test_assert_eq(prv_event_count(), 1);

  // The setting changing meanwhile doesn't unlock it
  touch_service_set_globally_enabled(false);
  touch_service_set_globally_enabled(true);
  pbl_test_assert(!s_touch_sensor_enabled);

  touch_service_set_locked(false);
  pbl_test_assert(touch_service_is_globally_enabled());
  pbl_test_assert(s_touch_sensor_enabled);

  // Unlocking leaves touch off when the setting is
  touch_service_set_globally_enabled(false);
  touch_service_set_locked(true);
  touch_service_set_locked(false);
  pbl_test_assert(!s_touch_sensor_enabled);
  touch_service_set_globally_enabled(true);

  prv_unsubscribe(PebbleTask_App);
}

PBL_TEST(touch, subscribe_while_disabled_keeps_sensor_off) {
  touch_service_set_globally_enabled(false);

  // Subscribing while disabled must not power the sensor up.
  prv_subscribe(PebbleTask_App);
  pbl_test_assert(!s_touch_sensor_enabled);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 0);

  // Re-enabling globally powers it up for the pre-existing subscriber.
  touch_service_set_globally_enabled(true);
  pbl_test_assert(s_touch_sensor_enabled);
  pbl_test_assert_eq(s_touch_sensor_enable_count, 1);

  prv_unsubscribe(PebbleTask_App);
}

PBL_TEST(touch, global_disable_drops_gestures) {
  // Gestures (tap/double-tap) must honor the kill switch too, not just the
  // finger up/down updates.
  touch_service_set_globally_enabled(false);

  touch_handle_gesture(TouchGesture_Tap, 10, 20);
  pbl_test_assert_eq(prv_event_count(), 0);

  touch_handle_gesture(TouchGesture_DoubleTap, 30, 40);
  pbl_test_assert_eq(prv_event_count(), 0);

  touch_service_set_globally_enabled(true);
}

PBL_TEST(touch, gestures_delivered_when_enabled) {
  touch_handle_gesture(TouchGesture_Tap, 10, 20);
  pbl_test_assert_eq(prv_event_count(), 1);

  pbl_test_assert_eq(s_gesture_count, 1);
  pbl_test_assert_eq(s_last_gesture.type, GestureEvent_Tap);
  pbl_test_assert_eq(s_last_gesture.x, 10);
  pbl_test_assert_eq(s_last_gesture.y, 20);
}

PBL_TEST(touch, wake_gate_latches_across_gesture) {
  // A session-gated Touchdown stamps non_navigational and latches it for the gesture.
  TouchWakeGateResult blocked = {.latch = true};
  TouchEvent td = {.type = TouchEvent_Touchdown};
  touch_wake_gate_stamp(&td, blocked);
  pbl_test_assert(td.non_navigational);

  // PositionUpdate and Liftoff carry the latch, regardless of their gate arg.
  TouchEvent pu = {.type = TouchEvent_PositionUpdate};
  touch_wake_gate_stamp(&pu, (TouchWakeGateResult){});
  pbl_test_assert(pu.non_navigational);

  TouchEvent lo = {.type = TouchEvent_Liftoff};
  touch_wake_gate_stamp(&lo, (TouchWakeGateResult){});
  pbl_test_assert(lo.non_navigational);

  // A fresh navigational Touchdown clears the latch for the next gesture.
  TouchWakeGateResult nav = {};
  TouchEvent td2 = {.type = TouchEvent_Touchdown};
  touch_wake_gate_stamp(&td2, nav);
  pbl_test_assert(!td2.non_navigational);

  TouchEvent pu2 = {.type = TouchEvent_PositionUpdate};
  touch_wake_gate_stamp(&pu2, (TouchWakeGateResult){});
  pbl_test_assert(!pu2.non_navigational);
}

PBL_TEST(touch, toggle_off_with_finger_down_emits_liftoff) {
  // Finger down, then the global toggle goes off: a Liftoff must be synthesized
  // with the last coordinates (not zeros) so the backlight hold unwinds.
  touch_handle_update(TouchState_FingerDown, 30, 40);
  prv_reset_event_count();

  touch_service_set_globally_enabled(false);
  pbl_test_assert_eq(prv_event_count(), 1);
  prv_assert_touch_event(TouchEvent_Liftoff, 30, 40);

  touch_service_set_globally_enabled(true);
}

PBL_TEST(touch, toggle_off_without_finger_no_liftoff) {
  // No finger down: toggling off must not fabricate a Liftoff.
  prv_reset_event_count();
  touch_service_set_globally_enabled(false);
  pbl_test_assert_eq(prv_event_count(), 0);
  touch_service_set_globally_enabled(true);
}

PBL_TEST(touch, injected_touch_arms_the_session) {
  // Injection is deliberate interaction: without arming, contact on the idle watchface is dropped
  // as unarmed and the whole gesture goes nowhere.
  touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20);
  pbl_test_assert_eq(s_session_arm_count, 1);
  pbl_test_assert_eq(s_last_arm_source, TouchSessionArmSource_Injected);
  prv_assert_touch_event(TouchEvent_Touchdown, 10, 20);

  // Only the touchdown arms; position updates do not re-arm.
  touch_handle_injected_update(TouchInjectPhase_Move, 10, 40);
  pbl_test_assert_eq(s_session_arm_count, 1);

  touch_handle_injected_update(TouchInjectPhase_End, 10, 40);
}

PBL_TEST(touch, injected_coordinates_skip_rotation) {
  touch_set_rotated(true);
  // Injected coordinates are the ones the UI observes, so left-hand mode must not mirror them
  // again: the caller states the direction it wants and the service takes it at its word.
  touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20);
  prv_assert_touch_event(TouchEvent_Touchdown, 10, 20);

  touch_handle_injected_update(TouchInjectPhase_End, 10, 20);
  touch_set_rotated(false);
}

PBL_TEST(touch, physical_touch_is_still_rotated) {
  touch_set_rotated(true);
  touch_handle_update(TouchState_FingerDown, 10, 20);
  // Mirrored against the display bounds, unlike the injected path above.
  prv_assert_touch_event(TouchEvent_Touchdown, PBL_DISPLAY_WIDTH - 1 - 10,
                         PBL_DISPLAY_HEIGHT - 1 - 20);

  touch_handle_update(TouchState_FingerUp, 10, 20);
  touch_set_rotated(false);
}

PBL_TEST(touch, injection_refused_while_a_finger_is_down) {
  touch_handle_update(TouchState_FingerDown, 10, 20);
  pbl_test_assert(!touch_injection_is_available());

  // The physical gesture owns the sensor; injection must not hijack it mid-touch.
  prv_reset_event_count();
  pbl_test_assert(!touch_handle_injected_update(TouchInjectPhase_Begin, 90, 90));
  pbl_test_assert_eq(prv_event_count(), 0);

  touch_handle_update(TouchState_FingerUp, 10, 20);
  pbl_test_assert(touch_injection_is_available());
}

PBL_TEST(touch, physical_touch_ignored_during_injection) {
  pbl_test_assert(touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20));

  // A real finger arriving mid-swipe would otherwise drag the synthetic path off course.
  prv_reset_event_count();
  touch_handle_update(TouchState_FingerDown, 90, 90);
  pbl_test_assert_eq(prv_event_count(), 0);

  // The injected gesture still owns the sensor and can finish.
  pbl_test_assert(touch_handle_injected_update(TouchInjectPhase_End, 10, 20));
  prv_assert_touch_event(TouchEvent_Liftoff, 10, 20);
}

PBL_TEST(touch, injection_unavailable_when_globally_disabled) {
  touch_service_set_globally_enabled(false);
  pbl_test_assert(!touch_injection_is_available());
  pbl_test_assert(!touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20));
  pbl_test_assert_eq(prv_event_count(), 0);

  touch_service_set_globally_enabled(true);
}

PBL_TEST(touch, disable_during_injection_releases_ownership) {
  pbl_test_assert(touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20));

  // Turning touch off mid-gesture ends it. The injected liftoff that would normally clear
  // ownership is itself dropped while disabled, so the release has to happen here or the sensor
  // stays owned by a gesture that can never finish.
  touch_service_set_globally_enabled(false);
  touch_service_set_globally_enabled(true);

  pbl_test_assert(touch_injection_is_available());

  // Physical touch works again...
  prv_reset_event_count();
  touch_handle_update(TouchState_FingerDown, 30, 40);
  prv_assert_touch_event(TouchEvent_Touchdown, 30, 40);
  touch_handle_update(TouchState_FingerUp, 30, 40);

  // ...and the next injected gesture still arms the session rather than assuming it already owns
  // the sensor.
  s_session_arm_count = 0;
  pbl_test_assert(touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20));
  pbl_test_assert_eq(s_session_arm_count, 1);
  touch_handle_injected_update(TouchInjectPhase_End, 10, 20);
}

PBL_TEST(touch, reset_releases_injection_ownership) {
  pbl_test_assert(touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20));
  touch_reset();

  pbl_test_assert(touch_injection_is_available());
  prv_reset_event_count();
  touch_handle_update(TouchState_FingerDown, 30, 40);
  prv_assert_touch_event(TouchEvent_Touchdown, 30, 40);
  touch_handle_update(TouchState_FingerUp, 30, 40);
}

PBL_TEST(touch, gesture_suppressed_during_injection) {
  pbl_test_assert(touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20));

  // Drivers report gestures next to the raw samples they came from; letting one through would
  // break the exclusive ownership the injected path is promised.
  prv_reset_event_count();
  touch_handle_gesture(TouchGesture_Tap, 90, 90);
  pbl_test_assert_eq(prv_event_count(), 0);

  touch_handle_injected_update(TouchInjectPhase_End, 10, 20);
}

PBL_TEST(touch, reset_mid_gesture_refuses_continuation) {
  pbl_test_assert(touch_handle_injected_update(TouchInjectPhase_Begin, 10, 20));
  // Anything that forces the finger state up mid-gesture takes the sensor away -- an app calling
  // touch_service_subscribe() reaches touch_reset() this way.
  touch_reset();

  // The rest of the path must be refused rather than taken as a fresh touchdown from the middle of
  // the gesture, which is what a phase-less API would have to guess at.
  prv_reset_event_count();
  pbl_test_assert(!touch_handle_injected_update(TouchInjectPhase_Move, 10, 40));
  pbl_test_assert(!touch_handle_injected_update(TouchInjectPhase_End, 10, 40));
  pbl_test_assert_eq(prv_event_count(), 0);

  // A brand new gesture is still fine.
  pbl_test_assert(touch_handle_injected_update(TouchInjectPhase_Begin, 50, 60));
  prv_assert_touch_event(TouchEvent_Touchdown, 50, 60);
  touch_handle_injected_update(TouchInjectPhase_End, 50, 60);
}

PBL_TEST(touch, packing_round_trips) {
  const TouchEvent in = {
    .type = TouchEvent_PositionUpdate,
    .non_navigational = true,
    .x = -5,
    .y = PBL_DISPLAY_HEIGHT - 1,
  };
  const TouchEvent out = touch_event_unpack(touch_event_pack(&in));
  pbl_test_assert_eq(out.type, in.type);
  pbl_test_assert(out.non_navigational);
  pbl_test_assert_eq(out.x, in.x);
  pbl_test_assert_eq(out.y, in.y);

  const GestureEvent g = {.type = GestureEvent_Palm, .x = PBL_DISPLAY_WIDTH - 1, .y = 0};
  const GestureEvent g_out = gesture_event_unpack(gesture_event_pack(&g));
  pbl_test_assert_eq(g_out.type, g.type);
  pbl_test_assert_eq(g_out.x, g.x);
  pbl_test_assert_eq(g_out.y, g.y);
}

PBL_TEST(touch, event_abi_unchanged) {
  // non_navigational rides in the padding after type:8; x/y offsets and the
  // overall size must not move, keeping the SDK struct app-compatible.
  pbl_test_assert_eq(offsetof(TouchEvent, x), 2);
  pbl_test_assert_eq(offsetof(TouchEvent, y), 4);
  pbl_test_assert(sizeof(TouchEvent) <= 9);
}
