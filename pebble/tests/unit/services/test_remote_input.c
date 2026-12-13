/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/input/input.h>
#include <pbl/pp/send.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/event_service_client.h>
#include <pebble/applib/platform.h>
#include <pebble/core/events.h>
#include <pebble/core/input_buttons.h>
#include <pebble/graphics/ui/recognizer/swipe.h>
#include <pebble/services/remote_input.h>
#include <pebble/services/touch/touch.h>

// Stubs
///////////////////////////////////////////////////////////////////////////////
#include <fake_pbl_malloc.h>
#include <fake_work.h>

#define MAX_RECORDED 32

static PebbleEvent s_events[MAX_RECORDED];
static int s_event_count;

bool pbl_in_isr(void) {
  return false;
}

void event_put_isr(PebbleEvent *event) {
  pbl_test_fail("remote input reports from a thread");
}

void event_put(PebbleEvent *event) {
  pbl_test_assert(s_event_count < MAX_RECORDED);
  s_events[s_event_count++] = *event;
}

static EventServiceInfo *s_comm_session_subscription;

void event_service_client_subscribe(EventServiceInfo *service_info) {
  pbl_test_assert_eq(PEBBLE_COMM_SESSION_EVENT, service_info->type);
  s_comm_session_subscription = service_info;
}

//! Delivers a comm session open/close event the way the event service would.
static void prv_put_comm_session_event(bool is_open, bool is_system) {
  pbl_test_assert(s_comm_session_subscription != nullptr);
  PebbleEvent event = {
    .type = PEBBLE_COMM_SESSION_EVENT,
    .bluetooth.comm_session_event = {
      .is_open = is_open,
      .is_system = is_system,
    },
  };
  s_comm_session_subscription->handler(&event, s_comm_session_subscription->context);
}

typedef struct RecordedTouch {
  TouchState state;
  int16_t x;
  int16_t y;
} RecordedTouch;

static RecordedTouch s_touches[MAX_RECORDED];
static int s_touch_count;
static bool s_injection_available;
//! Whether a sample is accepted once the gesture is under way, as opposed to whether a new one may
//! start; the touch service can withdraw the sensor mid-path.
static bool s_injection_accepts;

bool touch_handle_injected_update(TouchInjectPhase phase, int16_t x, int16_t y) {
  if (!s_injection_accepts) {
    return false;
  }
  pbl_test_assert(s_touch_count < MAX_RECORDED);
  const TouchState state =
      (phase == TouchInjectPhase_End) ? TouchState_FingerUp : TouchState_FingerDown;
  s_touches[s_touch_count++] = (RecordedTouch){.state = state, .x = x, .y = y};
  return true;
}

bool touch_injection_is_available(void) {
  return s_injection_available;
}

static uint8_t s_ack[8];
static int s_ack_length;
static int s_ack_count;

int pbl_pp_send(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                size_t length, uint32_t timeout_ms) {
  pbl_test_assert(length <= sizeof(s_ack));
  memcpy(s_ack, data, length);
  s_ack_length = length;
  s_ack_count++;
  return 0;
}

// Helpers
///////////////////////////////////////////////////////////////////////////////

// The service has exactly one timer, so it is the only item that can be pending.
static bool prv_timer_is_scheduled(void) {
  return fake_work_get_next() != nullptr;
}

static void prv_fire_timer(void) {
  fake_work_fire(fake_work_get_next());
}

static uint32_t prv_timer_timeout_ms(void) {
  return fake_work_timeout_ms(fake_work_get_next());
}

//! Run the injected sequence to completion, so the test sees what the rest of the system would.
static void prv_run_sequence(void) {
  for (int i = 0; i < MAX_RECORDED; i++) {
    if (!prv_timer_is_scheduled()) {
      return;
    }
    prv_fire_timer();
  }
  pbl_test_fail("injected sequence never finished");
}

//! Injected coordinates are the ones the UI observes; left-hand mode is the touch service's
//! business (see test_touch), so these read the samples straight back.
static int16_t prv_observed_y(int i) {
  return s_touches[i].y;
}

static int16_t prv_observed_x(int i) {
  return s_touches[i].x;
}

// Tests
///////////////////////////////////////////////////////////////////////////////

PBL_TEST_SETUP(remote_input) {
  input_buttons_enable();
  remote_input_init();
  s_event_count = 0;
  s_touch_count = 0;
  s_ack_count = 0;
  s_ack_length = 0;
  s_injection_available = true;
  s_injection_accepts = true;
}

PBL_TEST_TEARDOWN(remote_input) {
  prv_run_sequence();
  // Held buttons are module state that would otherwise leak into the next test.
  remote_input_button_set(0);
  input_buttons_set_rotated(false);
}

PBL_TEST(remote_input, button_press_emits_down_then_up) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_SELECT, 1, 50, 0));
  prv_run_sequence();

  pbl_test_assert_eq(2, s_event_count);
  pbl_test_assert_eq(PEBBLE_BUTTON_DOWN_EVENT, s_events[0].type);
  pbl_test_assert_eq(BUTTON_ID_SELECT, s_events[0].button.button_id);
  pbl_test_assert_eq(PEBBLE_BUTTON_UP_EVENT, s_events[1].type);
  pbl_test_assert_eq(BUTTON_ID_SELECT, s_events[1].button.button_id);
}

PBL_TEST(remote_input, button_press_repeats) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_UP, 3, 20, 10));
  prv_run_sequence();

  pbl_test_assert_eq(6, s_event_count);
  for (int i = 0; i < s_event_count; i++) {
    pbl_test_assert_eq(BUTTON_ID_UP, s_events[i].button.button_id);
    pbl_test_assert_eq((i % 2 == 0) ? PEBBLE_BUTTON_DOWN_EVENT : PEBBLE_BUTTON_UP_EVENT,
                       s_events[i].type);
  }
}

PBL_TEST(remote_input, button_hold_time_separates_down_from_up) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_BACK, 1, 700, 0));

  // First callback presses the button, and must schedule the release a full hold time later,
  // otherwise a "long press" would be indistinguishable from a short one.
  prv_fire_timer();
  pbl_test_assert_eq(PEBBLE_BUTTON_DOWN_EVENT, s_events[0].type);
  pbl_test_assert_eq(700, prv_timer_timeout_ms());
}

PBL_TEST(remote_input, wide_hold_time_is_not_shortened) {
  pbl_test_assert_eq(RemoteInputResult_Ok,
                     remote_input_button_press(BUTTON_ID_BACK, 1, UINT32_MAX, 0));
  prv_fire_timer();
  pbl_test_assert(prv_timer_timeout_ms() > UINT32_MAX / 2);
}

PBL_TEST(remote_input, zero_presses_leaves_no_button_held) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_SELECT, 0, 20, 0));
  prv_run_sequence();
  pbl_test_assert_eq(0, s_event_count);
}

PBL_TEST(remote_input, rejects_unknown_button) {
  pbl_test_assert_eq(RemoteInputResult_Invalid, remote_input_button_press(NUM_BUTTONS, 1, 20, 0));
  pbl_test_assert_eq(0, s_event_count);
}

PBL_TEST(remote_input, second_request_is_busy) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_SELECT, 1, 20, 0));
  pbl_test_assert_eq(RemoteInputResult_Busy, remote_input_button_press(BUTTON_ID_UP, 1, 20, 0));
  // Swipes share the timer, so they are single-flight against button presses too.
  pbl_test_assert_eq(RemoteInputResult_Busy, remote_input_swipe(RemoteInputSwipeDirection_Up, 150));

  prv_run_sequence();

  // ...and the next request is accepted once the sequence has drained.
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_UP, 1, 20, 0));
}

PBL_TEST(remote_input, button_set_holds_until_released) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_SELECT));

  // The button goes down and stays down: no timer runs it back up.
  pbl_test_assert_eq(1, s_event_count);
  pbl_test_assert_eq(PEBBLE_BUTTON_DOWN_EVENT, s_events[0].type);
  pbl_test_assert_eq(BUTTON_ID_SELECT, s_events[0].button.button_id);
  pbl_test_assert(!prv_timer_is_scheduled());

  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(0));
  pbl_test_assert_eq(2, s_event_count);
  pbl_test_assert_eq(PEBBLE_BUTTON_UP_EVENT, s_events[1].type);
  pbl_test_assert_eq(BUTTON_ID_SELECT, s_events[1].button.button_id);
}

PBL_TEST(remote_input, button_state_tracks_held_buttons) {
  pbl_test_assert_eq(0, input_buttons_get_state());
  pbl_test_assert_eq(RemoteInputResult_Ok,
                     remote_input_button_set((1 << BUTTON_ID_UP) | (1 << BUTTON_ID_SELECT)));
  pbl_test_assert_eq((1 << BUTTON_ID_UP) | (1 << BUTTON_ID_SELECT), input_buttons_get_state());
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(0));
  pbl_test_assert_eq(0, input_buttons_get_state());
}

PBL_TEST(remote_input, rotation_swaps_up_and_down_keys) {
  input_buttons_set_rotated(true);

  // The up key acts as down, and injected buttons stay the button they name.
  pbl_input_report_key(PBL_INPUT_KEY_UP, true, true);
  pbl_test_assert_eq(BUTTON_ID_DOWN, s_events[0].button.button_id);
  pbl_test_assert_eq(1 << BUTTON_ID_DOWN, input_buttons_get_state());
  pbl_input_report_key(PBL_INPUT_KEY_UP, false, true);

  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_UP));
  pbl_test_assert_eq(BUTTON_ID_UP, s_events[2].button.button_id);
  pbl_test_assert_eq(1 << BUTTON_ID_UP, input_buttons_get_state());
}

PBL_TEST(remote_input, button_set_holds_a_chord) {
  pbl_test_assert_eq(RemoteInputResult_Ok,
                     remote_input_button_set((1 << BUTTON_ID_BACK) | (1 << BUTTON_ID_SELECT)));

  pbl_test_assert_eq(2, s_event_count);
  pbl_test_assert_eq(PEBBLE_BUTTON_DOWN_EVENT, s_events[0].type);
  pbl_test_assert_eq(BUTTON_ID_BACK, s_events[0].button.button_id);
  pbl_test_assert_eq(PEBBLE_BUTTON_DOWN_EVENT, s_events[1].type);
  pbl_test_assert_eq(BUTTON_ID_SELECT, s_events[1].button.button_id);

  // Releasing one leaves the other held.
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_SELECT));
  pbl_test_assert_eq(3, s_event_count);
  pbl_test_assert_eq(PEBBLE_BUTTON_UP_EVENT, s_events[2].type);
  pbl_test_assert_eq(BUTTON_ID_BACK, s_events[2].button.button_id);
}

PBL_TEST(remote_input, button_set_only_emits_changes) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_UP));
  pbl_test_assert_eq(1, s_event_count);

  // Re-asserting the same mask is a no-op, not a second press.
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_UP));
  pbl_test_assert_eq(1, s_event_count);
}

PBL_TEST(remote_input, button_set_releases_before_pressing) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_UP));
  // Swapping one held button for another must not hold both at once, even momentarily.
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_DOWN));

  pbl_test_assert_eq(3, s_event_count);
  pbl_test_assert_eq(PEBBLE_BUTTON_UP_EVENT, s_events[1].type);
  pbl_test_assert_eq(BUTTON_ID_UP, s_events[1].button.button_id);
  pbl_test_assert_eq(PEBBLE_BUTTON_DOWN_EVENT, s_events[2].type);
  pbl_test_assert_eq(BUTTON_ID_DOWN, s_events[2].button.button_id);
}

PBL_TEST(remote_input, button_set_rejects_unknown_buttons) {
  pbl_test_assert_eq(RemoteInputResult_Invalid, remote_input_button_set(1 << NUM_BUTTONS));
  pbl_test_assert_eq(0, s_event_count);
}

PBL_TEST(remote_input, held_buttons_block_sequences) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_BACK));

  pbl_test_assert_eq(RemoteInputResult_Busy, remote_input_button_press(BUTTON_ID_UP, 1, 20, 0));
  pbl_test_assert_eq(RemoteInputResult_Busy, remote_input_swipe(RemoteInputSwipeDirection_Up, 150));

  // Releasing the hold lets sequences through again.
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(0));
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_UP, 1, 20, 0));
}

PBL_TEST(remote_input, session_close_releases_held_buttons) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_BACK));
  pbl_test_assert_eq(1, s_event_count);

  // Sessions opening, or a third-party app session closing, leave the hold alone: only the phone
  // (system) session can have asked for it.
  prv_put_comm_session_event(true /* is_open */, true /* is_system */);
  prv_put_comm_session_event(false /* is_open */, false /* is_system */);
  pbl_test_assert_eq(1, s_event_count);

  // The phone's session closing releases the hold: nothing else ever could have.
  prv_put_comm_session_event(false /* is_open */, true /* is_system */);
  pbl_test_assert_eq(2, s_event_count);
  pbl_test_assert_eq(PEBBLE_BUTTON_UP_EVENT, s_events[1].type);
  pbl_test_assert_eq(BUTTON_ID_BACK, s_events[1].button.button_id);

  // ...and injected sequences are admitted again.
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_UP, 1, 20, 0));
}

PBL_TEST(remote_input, running_sequence_blocks_button_set) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_SELECT, 1, 20, 0));
  pbl_test_assert_eq(RemoteInputResult_Busy, remote_input_button_set(1 << BUTTON_ID_BACK));

  prv_run_sequence();
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_set(1 << BUTTON_ID_BACK));
}

PBL_TEST(remote_input, endpoint_acks_a_button_set_command) {
  const uint8_t msg[] = {0x02, (1 << BUTTON_ID_BACK) | (1 << BUTTON_ID_SELECT)};
  remote_input_protocol_msg_callback(nullptr, msg, sizeof(msg));

  pbl_test_assert_eq(1, s_ack_count);
  pbl_test_assert_eq(2, s_ack_length);
  pbl_test_assert_eq(0x02, s_ack[0]);
  pbl_test_assert_eq(RemoteInputResult_Ok, s_ack[1]);
  pbl_test_assert_eq(2, s_event_count);
}

PBL_TEST(remote_input, swipe_up_travels_up_in_a_straight_line) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_swipe(RemoteInputSwipeDirection_Up, 150));
  prv_run_sequence();

  // Touchdown, the position updates, then liftoff.
  pbl_test_assert(s_touch_count >= 4);
  pbl_test_assert_eq(TouchState_FingerDown, s_touches[0].state);
  pbl_test_assert_eq(TouchState_FingerUp, s_touches[s_touch_count - 1].state);

  const int last_down = s_touch_count - 2;
  for (int i = 1; i <= last_down; i++) {
    pbl_test_assert_eq(TouchState_FingerDown, s_touches[i].state);
    // Straight: the swipe recognizer fails a path that wanders off the major axis.
    pbl_test_assert_eq(prv_observed_x(0), prv_observed_x(i));
    // Monotonically upward, so the direction can't be ambiguous.
    pbl_test_assert(prv_observed_y(i) < prv_observed_y(i - 1));
  }

  // Long enough for the recognizer's 30px minimum.
  pbl_test_assert(prv_observed_y(0) - prv_observed_y(last_down) >= 30);
}

PBL_TEST(remote_input, swipe_right_travels_right) {
  pbl_test_assert_eq(RemoteInputResult_Ok,
                     remote_input_swipe(RemoteInputSwipeDirection_Right, 150));
  prv_run_sequence();

  const int last_down = s_touch_count - 2;
  pbl_test_assert_eq(prv_observed_y(0), prv_observed_y(last_down));
  pbl_test_assert(prv_observed_x(last_down) - prv_observed_x(0) >= 30);
}

PBL_TEST(remote_input, swipe_left_travels_left) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_swipe(RemoteInputSwipeDirection_Left, 150));
  prv_run_sequence();

  const int last_down = s_touch_count - 2;
  pbl_test_assert_eq(prv_observed_y(0), prv_observed_y(last_down));
  pbl_test_assert(prv_observed_x(0) - prv_observed_x(last_down) >= 30);
}

PBL_TEST(remote_input, swipe_down_travels_down) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_swipe(RemoteInputSwipeDirection_Down, 150));
  prv_run_sequence();

  const int last_down = s_touch_count - 2;
  pbl_test_assert_eq(prv_observed_x(0), prv_observed_x(last_down));
  pbl_test_assert(prv_observed_y(last_down) - prv_observed_y(0) >= 30);
}

PBL_TEST(remote_input, swipe_rejected_when_injection_unavailable) {
  // Touch off, or a real finger already on the screen: report it rather than acknowledging a
  // gesture the touch service would drop on the floor.
  s_injection_available = false;
  pbl_test_assert_eq(RemoteInputResult_Invalid,
                     remote_input_swipe(RemoteInputSwipeDirection_Up, 150));
  pbl_test_assert_eq(0, s_touch_count);
}

PBL_TEST(remote_input, rejects_swipe_slower_than_the_recognizer_allows) {
  // Above the recognizer's maximum the path is a pan; acknowledging it would promise a swipe that
  // can never be reported.
  pbl_test_assert_eq(RemoteInputResult_Invalid,
                     remote_input_swipe(RemoteInputSwipeDirection_Up, SWIPE_MAX_DURATION_MS + 1));
  pbl_test_assert_eq(0, s_touch_count);

  pbl_test_assert_eq(RemoteInputResult_Ok,
                     remote_input_swipe(RemoteInputSwipeDirection_Up, SWIPE_MAX_DURATION_MS));
}

PBL_TEST(remote_input, cap_duration_swipe_stays_inside_the_recognizer_window) {
  pbl_test_assert_eq(RemoteInputResult_Ok,
                     remote_input_swipe(RemoteInputSwipeDirection_Up, SWIPE_MAX_DURATION_MS));

  // Touchdown fires immediately; sum what the rest of the path is scheduled to take.
  prv_fire_timer();
  uint32_t scheduled_ms = 0;
  while (prv_timer_is_scheduled()) {
    scheduled_ms += prv_timer_timeout_ms();
    prv_fire_timer();
  }

  // The recognizer measures touchdown-to-liftoff in wall-clock time and rejects anything past the
  // maximum, so a path scheduled to land exactly on it would fail under any dispatch latency. A
  // swipe that was acknowledged Ok must leave headroom.
  pbl_test_assert_eq(TouchState_FingerUp, s_touches[s_touch_count - 1].state);
  pbl_test_assert(scheduled_ms < SWIPE_MAX_DURATION_MS);
}

PBL_TEST(remote_input, swipe_aborts_when_injection_is_refused) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_swipe(RemoteInputSwipeDirection_Up, 150));
  // Touchdown lands, then the touch service takes the sensor away mid-path.
  prv_fire_timer();
  pbl_test_assert_eq(1, s_touch_count);
  s_injection_accepts = false;
  prv_fire_timer();

  // The sequence stops instead of leaving a half-finished path behind, and frees its claim so the
  // next request is not stuck reporting Busy.
  pbl_test_assert(!prv_timer_is_scheduled());
  s_injection_accepts = true;
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_button_press(BUTTON_ID_UP, 1, 20, 0));
}

PBL_TEST(remote_input, swipe_stays_on_screen) {
  const RemoteInputSwipeDirection directions[] = {
    RemoteInputSwipeDirection_Up,
    RemoteInputSwipeDirection_Down,
    RemoteInputSwipeDirection_Left,
    RemoteInputSwipeDirection_Right,
  };
  for (unsigned d = 0; d < PBL_ARRAY_SIZE(directions); d++) {
    s_touch_count = 0;
    pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_swipe(directions[d], 150));
    prv_run_sequence();
    for (int i = 0; i < s_touch_count; i++) {
      pbl_test_assert(s_touches[i].x >= 0 && s_touches[i].x < PBL_DISPLAY_WIDTH);
      pbl_test_assert(s_touches[i].y >= 0 && s_touches[i].y < PBL_DISPLAY_HEIGHT);
    }
  }
}

PBL_TEST(remote_input, rejects_unknown_swipe_direction) {
  pbl_test_assert_eq(RemoteInputResult_Invalid,
                     remote_input_swipe(RemoteInputSwipeDirectionCount, 150));
  pbl_test_assert_eq(0, s_touch_count);
}

PBL_TEST(remote_input, touch_without_moving_is_a_tap) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_touch(40, 60, 40, 60, 100));
  prv_run_sequence();

  pbl_test_assert_eq(2, s_touch_count);
  pbl_test_assert_eq(TouchState_FingerDown, s_touches[0].state);
  pbl_test_assert_eq(TouchState_FingerUp, s_touches[1].state);
  for (int i = 0; i < s_touch_count; i++) {
    pbl_test_assert_eq(40, s_touches[i].x);
    pbl_test_assert_eq(60, s_touches[i].y);
  }
}

PBL_TEST(remote_input, touch_drags_from_start_to_end) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_touch(10, 20, 50, 80, 300));
  prv_run_sequence();

  pbl_test_assert(s_touch_count >= 4);
  pbl_test_assert_eq(10, s_touches[0].x);
  pbl_test_assert_eq(20, s_touches[0].y);
  const int last = s_touch_count - 1;
  pbl_test_assert_eq(TouchState_FingerUp, s_touches[last].state);
  pbl_test_assert_eq(50, s_touches[last].x);
  pbl_test_assert_eq(80, s_touches[last].y);
  for (int i = 1; i < last; i++) {
    pbl_test_assert_eq(TouchState_FingerDown, s_touches[i].state);
    pbl_test_assert(s_touches[i].x > s_touches[i - 1].x);
    pbl_test_assert(s_touches[i].y > s_touches[i - 1].y);
  }
}

PBL_TEST(remote_input, touch_takes_the_requested_duration) {
  pbl_test_assert_eq(RemoteInputResult_Ok, remote_input_touch(10, 20, 50, 80, 600));

  prv_fire_timer();
  uint32_t scheduled_ms = 0;
  while (prv_timer_is_scheduled()) {
    scheduled_ms += prv_timer_timeout_ms();
    prv_fire_timer();
  }
  pbl_test_assert_eq(600, scheduled_ms);
}

PBL_TEST(remote_input, rejects_touch_off_screen) {
  pbl_test_assert_eq(RemoteInputResult_Invalid, remote_input_touch(-1, 0, 0, 0, 100));
  pbl_test_assert_eq(RemoteInputResult_Invalid,
                     remote_input_touch(0, 0, PBL_DISPLAY_WIDTH, 0, 100));
  pbl_test_assert_eq(RemoteInputResult_Invalid,
                     remote_input_touch(0, 0, 0, PBL_DISPLAY_HEIGHT, 100));
  pbl_test_assert_eq(0, s_touch_count);
}

PBL_TEST(remote_input, touch_rejected_when_injection_unavailable) {
  s_injection_available = false;
  pbl_test_assert_eq(RemoteInputResult_Invalid, remote_input_touch(40, 60, 40, 60, 100));
  pbl_test_assert_eq(0, s_touch_count);
}

PBL_TEST(remote_input, endpoint_acks_a_button_command) {
  // command=button, button=down, presses=2, hold=0x0032, gap=0x000a
  const uint8_t msg[] = {0x00, 0x03, 0x02, 0x00, 0x32, 0x00, 0x0a};
  remote_input_protocol_msg_callback(nullptr, msg, sizeof(msg));

  pbl_test_assert_eq(1, s_ack_count);
  pbl_test_assert_eq(2, s_ack_length);
  pbl_test_assert_eq(0x00, s_ack[0]);
  pbl_test_assert_eq(RemoteInputResult_Ok, s_ack[1]);

  prv_run_sequence();
  pbl_test_assert_eq(4, s_event_count);
  pbl_test_assert_eq(BUTTON_ID_DOWN, s_events[0].button.button_id);
}

PBL_TEST(remote_input, endpoint_acks_a_swipe_command) {
  // command=swipe, direction=left, duration=0 (watch default)
  const uint8_t msg[] = {0x01, 0x02, 0x00, 0x00};
  remote_input_protocol_msg_callback(nullptr, msg, sizeof(msg));

  pbl_test_assert_eq(RemoteInputResult_Ok, s_ack[1]);
  prv_run_sequence();

  const int last_down = s_touch_count - 2;
  pbl_test_assert(prv_observed_x(0) - prv_observed_x(last_down) >= 30);
}

PBL_TEST(remote_input, endpoint_acks_a_touch_command) {
  // command=touch, (0x0010, 0x0020) -> (0x0030, 0x0020), duration=0 (watch default)
  const uint8_t msg[] = {0x03, 0x00, 0x10, 0x00, 0x20, 0x00, 0x30, 0x00, 0x20, 0x00, 0x00};
  remote_input_protocol_msg_callback(nullptr, msg, sizeof(msg));

  pbl_test_assert_eq(0x03, s_ack[0]);
  pbl_test_assert_eq(RemoteInputResult_Ok, s_ack[1]);
  prv_run_sequence();

  pbl_test_assert_eq(0x10, s_touches[0].x);
  pbl_test_assert_eq(0x30, s_touches[s_touch_count - 1].x);
  pbl_test_assert_eq(0x20, s_touches[s_touch_count - 1].y);
}

PBL_TEST(remote_input, endpoint_rejects_malformed_messages) {
  const uint8_t truncated[] = {0x00, 0x03};
  remote_input_protocol_msg_callback(nullptr, truncated, sizeof(truncated));
  pbl_test_assert_eq(RemoteInputResult_Invalid, s_ack[1]);

  const uint8_t unknown_command[] = {0x7f, 0x00, 0x00, 0x00};
  remote_input_protocol_msg_callback(nullptr, unknown_command, sizeof(unknown_command));
  pbl_test_assert_eq(0x7f, s_ack[0]);
  pbl_test_assert_eq(RemoteInputResult_Invalid, s_ack[1]);

  remote_input_protocol_msg_callback(nullptr, unknown_command, 0);
  pbl_test_assert_eq(RemoteInputResult_Invalid, s_ack[1]);

  pbl_test_assert_eq(0, s_event_count);
  pbl_test_assert_eq(0, s_touch_count);
}
