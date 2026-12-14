/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>

#include <pbl_test.h>
#include <pebble/graphics/ui/recognizer/manager.h>
#include <pebble/graphics/ui/recognizer/pan.h>
#include <pebble/graphics/ui/recognizer/recognizer.h>
#include <subsys/graphics/ui/recognizer/impl.h>
#include <subsys/graphics/ui/recognizer/recognizer.h>

// Fakes
#include <fake_rtc.h>

// Stubs
#include "test_recognizer_impl.h"

#include <pbl/util/units.h>

// The manager is not under test here; swallow the notification.
void recognizer_manager_handle_state_change(RecognizerManager *manager, Recognizer *changed) {
}

static RecognizerEvent s_last_event;

static void prv_event_cb(const Recognizer *recognizer, RecognizerEvent event) {
  s_last_event = event;
}

// setup and teardown
PBL_TEST_SETUP(pan) {
  s_last_event = -1;
  fake_rtc_init(0, 0);
}

PBL_TEST_TEARDOWN(pan) {
}

// Helpers
static void prv_dispatch(Recognizer *r, TouchEventType type, int16_t x, int16_t y) {
  const TouchEvent e = {
    .type = type,
    .x = x,
    .y = y,
  };
  recognizer_handle_touch_event(r, &e);
}

static void prv_advance_ms(uint32_t ms) {
  fake_rtc_increment_ticks((uint64_t)ms * PBL_TICK_HZ / PBL_MSEC_PER_SEC);
}

// tests

// Started fires exactly when the locked-axis movement crosses the threshold, not before. Movement
// right at the threshold (10px) is not enough; one pixel more starts the pan.
PBL_TEST(pan, starts_when_threshold_crossed) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);

  // 10px in x is within the inclusive threshold: still Possible.
  prv_dispatch(r, TouchEvent_PositionUpdate, 60, 50);
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Possible);

  // 11px in x crosses the threshold: Started.
  prv_dispatch(r, TouchEvent_PositionUpdate, 61, 50);
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Started);
  pbl_test_assert_eq(s_last_event, RecognizerEvent_Started);
}

// Movement exactly at the axis-dominance ratio (dx == 2 * dy) is ambiguous, so the pan stays
// Possible even though the threshold is crossed; one more pixel on the dominant axis makes it
// unambiguous and starts. Pins the dominance boundary that the 15/15 and 40/5 cases leave far off.
PBL_TEST(pan, dominance_at_ratio_stays_possible) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  // dx = 20, dy = 10: dx == 2 * dy exactly, so neither axis dominates (threshold is crossed).
  prv_dispatch(r, TouchEvent_PositionUpdate, 70, 60);
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Possible);
}

PBL_TEST(pan, dominance_over_ratio_starts) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  // dx = 21, dy = 10: dx > 2 * dy, horizontal dominates and matches the lock: Started.
  prv_dispatch(r, TouchEvent_PositionUpdate, 71, 60);
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Started);
}

// At the instant Started fires, delta_since_start is exactly (0, 0) (the anti-jump guarantee),
// while total_delta reflects the full movement from touchdown.
PBL_TEST(pan, delta_since_start_zero_at_start) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  prv_dispatch(r, TouchEvent_PositionUpdate, 65, 50);

  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Started);
  pbl_test_assert_eq(pan_recognizer_get_delta_since_start(r).x, 0);
  pbl_test_assert_eq(pan_recognizer_get_delta_since_start(r).y, 0);
  // total_delta still measures from the touchdown point.
  pbl_test_assert_eq(pan_recognizer_get_total_delta(r).x, 15);
  pbl_test_assert_eq(pan_recognizer_get_total_delta(r).y, 0);
}

// After Started, each position update emits an Updated event with a growing delta_since_start; the
// per-event delta and the total delta track the movement too.
PBL_TEST(pan, updated_events_grow) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  prv_dispatch(r, TouchEvent_PositionUpdate, 61, 50); // Started, anchor at x=61
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Started);

  prv_dispatch(r, TouchEvent_PositionUpdate, 71, 50);
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Updated);
  pbl_test_assert_eq(s_last_event, RecognizerEvent_Updated);
  pbl_test_assert_eq(pan_recognizer_get_delta_since_start(r).x, 10);
  pbl_test_assert_eq(pan_recognizer_get_delta_since_prev(r).x, 10);
  pbl_test_assert_eq(pan_recognizer_get_total_delta(r).x, 21);

  prv_dispatch(r, TouchEvent_PositionUpdate, 91, 50);
  pbl_test_assert_eq(pan_recognizer_get_delta_since_start(r).x, 30);
  pbl_test_assert_eq(pan_recognizer_get_delta_since_prev(r).x, 20);
  pbl_test_assert_eq(pan_recognizer_get_total_delta(r).x, 41);
}

// A pan locked to the horizontal axis fails when the finger instead moves unambiguously along the
// vertical (foreign) axis past the threshold.
PBL_TEST(pan, foreign_axis_fails) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  prv_dispatch(r, TouchEvent_PositionUpdate, 50, 61); // 11px vertical dominates, threshold crossed

  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Failed);
}

// Ambiguous (diagonal) movement, even past the threshold, keeps the recognizer Possible: it waits
// for the movement to resolve to a dominant axis.
PBL_TEST(pan, ambiguous_stays_possible) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  // 15px in each axis: neither axis dominates by the 2x factor.
  prv_dispatch(r, TouchEvent_PositionUpdate, 65, 65);
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Possible);

  // Resolving to a clear horizontal movement then starts the pan.
  prv_dispatch(r, TouchEvent_PositionUpdate, 90, 55);
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Started);
}

// A vertical pan starts on downward movement and completes on liftoff, reporting a non-zero
// velocity along the locked axis.
PBL_TEST(pan, completes_with_velocity) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Vertical);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  prv_advance_ms(20);
  prv_dispatch(r, TouchEvent_PositionUpdate, 50, 70); // Started
  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Started);
  prv_advance_ms(20);
  prv_dispatch(r, TouchEvent_PositionUpdate, 50, 90); // Updated
  prv_advance_ms(20);
  // Liftoff coordinates are ignored; the end point is the last position update.
  prv_dispatch(r, TouchEvent_Liftoff, 0, 0);

  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Completed);
  pbl_test_assert_eq(s_last_event, RecognizerEvent_Completed);
  const GPoint v = pan_recognizer_get_velocity(r);
  pbl_test_assert(v.y > 0);
}

// A liftoff at (0, 0) does not corrupt the reported movement: the driver's
// finger-up recovery delivers (0, 0), but the total delta must stay anchored to
// the last position update, not swing back toward the origin.
PBL_TEST(pan, liftoff_origin_ignored) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  prv_advance_ms(20);
  prv_dispatch(r, TouchEvent_PositionUpdate, 90, 50); // Started, dx = 40
  prv_advance_ms(20);
  prv_dispatch(r, TouchEvent_Liftoff, 0, 0);

  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Completed);
  // 90 - 50 = 40, not 0 - 50 = -50 as a liftoff-coordinate leak would report.
  pbl_test_assert_eq(pan_recognizer_get_total_delta(r).x, 40);
  pbl_test_assert_eq(pan_recognizer_get_total_delta(r).y, 0);
}

// A liftoff before the pan ever starts (finger never crossed the threshold) fails: it is not a pan.
PBL_TEST(pan, liftoff_before_start_fails) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  prv_dispatch(r, TouchEvent_PositionUpdate, 55, 50); // only 5px, stays Possible
  prv_advance_ms(50);
  prv_dispatch(r, TouchEvent_Liftoff, 0, 0);

  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Failed);
}

// dt == 0: two position updates at the same tick yield zero velocity with no divide-by-zero.
PBL_TEST(pan, zero_dt_velocity_zero) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  prv_dispatch(r, TouchEvent_PositionUpdate, 70, 50); // Started, same tick as touchdown
  prv_dispatch(r, TouchEvent_Liftoff, 0, 0);

  pbl_test_assert_eq(recognizer_get_state(r), RecognizerState_Completed);
  const GPoint v = pan_recognizer_get_velocity(r);
  pbl_test_assert_eq(v.x, 0);
  pbl_test_assert_eq(v.y, 0);
}

// A gesture with no intermediate position events reports zero velocity with no crash.
PBL_TEST(pan, no_events_velocity_zero) {
  NEW_RECOGNIZER(r) = pan_recognizer_create(prv_event_cb, nullptr, PanAxis_Horizontal);

  prv_dispatch(r, TouchEvent_Touchdown, 50, 50);
  const GPoint v = pan_recognizer_get_velocity(r);
  pbl_test_assert_eq(v.x, 0);
  pbl_test_assert_eq(v.y, 0);
}
