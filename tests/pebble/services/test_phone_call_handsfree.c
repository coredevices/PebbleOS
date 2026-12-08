/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/pp/session.h>
#include <pbl/util/testing.h>

#include <clar.h>
#include <fff.h>
#include <kernel/events.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/notifications/alerts.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/phone_call_util.h>

extern PBL_T_STATIC void prv_handle_phone_event(PebbleEvent *e, void *context);

///////////////////////////////////////////////////////////
// Stubs
///////////////////////////////////////////////////////////

bool alerts_should_notify_for_type(AlertType type) {
  return true;
}

void pp_get_phone_state(void) {
}

void pp_get_phone_state_set_enabled(bool enabled) {
}

static unsigned int s_destroyed;

void phone_call_util_destroy_caller(PebblePhoneCaller *caller) {
  if (caller) {
    s_destroyed++;
  }
}

// One timer, as the service has one
static EventedTimerCallback s_timer_cb;

EventedTimerID evented_timer_register(uint32_t timeout_ms, bool repeating,
                                      EventedTimerCallback callback, void *callback_data) {
  cl_assert(s_timer_cb == nullptr);
  s_timer_cb = callback;
  return 1;
}

void evented_timer_cancel(EventedTimerID timer) {
  if (timer != EVENTED_TIMER_INVALID_ID) {
    s_timer_cb = nullptr;
  }
}

static void prv_fire_timer(void) {
  EventedTimerCallback cb = s_timer_cb;

  cl_assert(cb != nullptr);
  s_timer_cb = nullptr;
  cb(nullptr);
}

static bool s_handsfree_connected;

bool bt_handsfree_is_connected(void) {
  return s_handsfree_connected;
}

FAKE_VALUE_FUNC(int, bt_handsfree_answer);
FAKE_VALUE_FUNC(int, bt_handsfree_hangup);
FAKE_VOID_FUNC(ancs_perform_action, uint32_t, uint8_t);
FAKE_VOID_FUNC(ancs_phone_call_temporarily_block_missed_calls);
FAKE_VOID_FUNC(pp_answer_call, uint32_t);
FAKE_VOID_FUNC(pp_decline_call, uint32_t);

FAKE_VOID_FUNC(phone_ui_handle_incoming_call, PebblePhoneCaller *, bool, PhoneCallSource);
FAKE_VOID_FUNC(phone_ui_handle_outgoing_call, PebblePhoneCaller *);
FAKE_VOID_FUNC(phone_ui_handle_missed_call);
FAKE_VOID_FUNC(phone_ui_handle_call_start, bool);
FAKE_VOID_FUNC(phone_ui_handle_call_end, bool, bool);
FAKE_VOID_FUNC(phone_ui_handle_call_hide);
FAKE_VOID_FUNC(phone_ui_handle_caller_id, PebblePhoneCaller *);

///////////////////////////////////////////////////////////
// Helpers
///////////////////////////////////////////////////////////

#define ANCS_CALL_UID  1
#define ANCS_OTHER_UID 2

static PebblePhoneCaller s_number = {.number = "555123"};
static PebblePhoneCaller s_named = {.number = "555123", .name = "John Doe"};
static PebblePhoneCaller s_ancs_caller = {.number = "John Doe"};

static void prv_put(PhoneEventType type, PhoneCallSource source, uint32_t call_identifier,
                    PebblePhoneCaller *caller) {
  PebbleEvent phone_event = {
    .type = PEBBLE_PHONE_EVENT,
    .phone = {
      .type = type,
      .source = source,
      .call_identifier = call_identifier,
      .caller = caller,
    }
  };
  prv_handle_phone_event(&phone_event, nullptr);
}

static void prv_put_handsfree(PhoneEventType type, PebblePhoneCaller *caller) {
  prv_put(type, PhoneCallSource_Handsfree, 0, caller);
}

static void prv_reset_fakes(void) {
  RESET_FAKE(bt_handsfree_answer);
  RESET_FAKE(bt_handsfree_hangup);
  RESET_FAKE(ancs_perform_action);
  RESET_FAKE(ancs_phone_call_temporarily_block_missed_calls);
  RESET_FAKE(pp_answer_call);
  RESET_FAKE(pp_decline_call);
  RESET_FAKE(phone_ui_handle_incoming_call);
  RESET_FAKE(phone_ui_handle_outgoing_call);
  RESET_FAKE(phone_ui_handle_missed_call);
  RESET_FAKE(phone_ui_handle_call_start);
  RESET_FAKE(phone_ui_handle_call_end);
  RESET_FAKE(phone_ui_handle_call_hide);
  RESET_FAKE(phone_ui_handle_caller_id);
  FFF_RESET_HISTORY();
}

///////////////////////////////////////////////////////////
// Tests
///////////////////////////////////////////////////////////

void test_phone_call_handsfree__initialize(void) {
  phone_call_service_init();
  s_handsfree_connected = true;
  s_destroyed = 0;
  prv_reset_fakes();
}

void test_phone_call_handsfree__cleanup(void) {
  // Leaves no call in progress and nothing held for the next test
  prv_put_handsfree(PhoneEventType_Disconnect, nullptr);
  prv_put(PhoneEventType_Disconnect, PhoneCallSource_PP, 0, nullptr);
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  s_timer_cb = nullptr;
}

void test_phone_call_handsfree__call_answered_on_the_watch(void) {
  // Without the mobile app, which hands-free does not need
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 1);
  cl_assert(phone_ui_handle_incoming_call_fake.arg0_val == &s_number);
  cl_assert(phone_ui_handle_incoming_call_fake.arg1_val);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.arg2_val, PhoneCallSource_Handsfree);
  cl_assert_equal_i(s_destroyed, 1);

  phone_call_answer();
  cl_assert_equal_i(bt_handsfree_answer_fake.call_count, 1);
  cl_assert_equal_i(pp_answer_call_fake.call_count, 0);
  cl_assert_equal_i(ancs_perform_action_fake.call_count, 0);

  // The call goes on here, and can be hung up
  prv_put_handsfree(PhoneEventType_Start, nullptr);
  cl_assert_equal_i(phone_ui_handle_call_start_fake.call_count, 1);
  cl_assert(phone_ui_handle_call_start_fake.arg0_val);

  // It ended: it was not declined
  prv_put_handsfree(PhoneEventType_End, nullptr);
  cl_assert_equal_i(phone_ui_handle_call_end_fake.call_count, 1);
  cl_assert(phone_ui_handle_call_end_fake.arg0_val);
  cl_assert(!phone_ui_handle_call_end_fake.arg1_val);
}

void test_phone_call_handsfree__call_hung_up_on_the_watch(void) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  phone_call_answer();
  prv_put_handsfree(PhoneEventType_Start, nullptr);

  phone_call_decline();
  cl_assert_equal_i(bt_handsfree_hangup_fake.call_count, 1);
  cl_assert_equal_i(pp_decline_call_fake.call_count, 0);

  // What the phone then tells is of no call
  prv_put_handsfree(PhoneEventType_End, nullptr);
  cl_assert_equal_i(phone_ui_handle_call_end_fake.call_count, 0);
}

void test_phone_call_handsfree__call_declined_on_the_watch(void) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);

  phone_call_decline();
  cl_assert_equal_i(bt_handsfree_hangup_fake.call_count, 1);
  cl_assert_equal_i(ancs_phone_call_temporarily_block_missed_calls_fake.call_count, 1);

  prv_put_handsfree(PhoneEventType_Hide, nullptr);
  cl_assert_equal_i(phone_ui_handle_call_hide_fake.call_count, 0);
}

void test_phone_call_handsfree__call_that_stops_ringing(void) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);

  prv_put_handsfree(PhoneEventType_Hide, nullptr);
  cl_assert_equal_i(phone_ui_handle_call_hide_fake.call_count, 1);

  // The next one is shown
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 2);
}

void test_phone_call_handsfree__hands_free_lost_during_a_call(void) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  phone_call_answer();
  prv_put_handsfree(PhoneEventType_Start, nullptr);

  prv_put_handsfree(PhoneEventType_Disconnect, nullptr);
  cl_assert_equal_i(phone_ui_handle_call_end_fake.call_count, 1);
  cl_assert(!phone_ui_handle_call_end_fake.arg0_val);
  cl_assert(phone_ui_handle_call_end_fake.arg1_val);
}

void test_phone_call_handsfree__who_calls(void) {
  prv_put_handsfree(PhoneEventType_Incoming, nullptr);

  // The number, and then the name
  prv_put_handsfree(PhoneEventType_CallerID, &s_number);
  cl_assert_equal_i(phone_ui_handle_caller_id_fake.call_count, 1);
  cl_assert(phone_ui_handle_caller_id_fake.arg0_val == &s_number);
  prv_put_handsfree(PhoneEventType_CallerID, &s_named);
  cl_assert_equal_i(phone_ui_handle_caller_id_fake.call_count, 2);
  cl_assert(phone_ui_handle_caller_id_fake.arg0_val == &s_named);
}

void test_phone_call_handsfree__another_source_tells_the_call_first(void) {
  // It waits for hands-free
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 0);
  cl_assert_equal_i(s_destroyed, 0);
  cl_assert(s_timer_cb != nullptr);

  // Which shows the call, with who calls as the other source told
  prv_put_handsfree(PhoneEventType_Incoming, nullptr);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 1);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.arg2_val, PhoneCallSource_Handsfree);
  cl_assert_equal_i(phone_ui_handle_caller_id_fake.call_count, 1);
  cl_assert(phone_ui_handle_caller_id_fake.arg0_val == &s_ancs_caller);
  cl_assert_equal_i(s_destroyed, 1);
  cl_assert(s_timer_cb == nullptr);

  // A number does not replace it, a name does
  prv_put_handsfree(PhoneEventType_CallerID, &s_number);
  cl_assert_equal_i(phone_ui_handle_caller_id_fake.call_count, 1);
  prv_put_handsfree(PhoneEventType_CallerID, &s_named);
  cl_assert_equal_i(phone_ui_handle_caller_id_fake.call_count, 2);

  // The call is answered over hands-free
  phone_call_answer();
  cl_assert_equal_i(bt_handsfree_answer_fake.call_count, 1);
  cl_assert_equal_i(ancs_perform_action_fake.call_count, 0);
}

void test_phone_call_handsfree__another_source_tells_the_call_later(void) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);

  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 1);
  cl_assert_equal_i(phone_ui_handle_caller_id_fake.call_count, 1);
  cl_assert(phone_ui_handle_caller_id_fake.arg0_val == &s_ancs_caller);
  cl_assert(s_timer_cb == nullptr);

  // The rest of what it tells is left out: hands-free tells how the call goes
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  prv_put(PhoneEventType_End, PhoneCallSource_PP, 0, nullptr);
  prv_put(PhoneEventType_Start, PhoneCallSource_PP, 0, nullptr);
  cl_assert_equal_i(phone_ui_handle_call_hide_fake.call_count, 0);
  cl_assert_equal_i(phone_ui_handle_call_end_fake.call_count, 0);
  cl_assert_equal_i(phone_ui_handle_call_start_fake.call_count, 0);
}

void test_phone_call_handsfree__another_source_tells_a_call_that_waits(void) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_named);
  prv_put_handsfree(PhoneEventType_Start, nullptr);

  // Who calls is not who the call in course is with
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 1);
  cl_assert_equal_i(phone_ui_handle_caller_id_fake.call_count, 0);
  cl_assert_equal_i(s_destroyed, 2);
  cl_assert(s_timer_cb == nullptr);
}

void test_phone_call_handsfree__call_that_waited_rings_once_the_other_ends(void) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_named);
  prv_put_handsfree(PhoneEventType_Start, nullptr);

  prv_put_handsfree(PhoneEventType_End, nullptr);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  cl_assert_equal_i(phone_ui_handle_call_end_fake.call_count, 1);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 2);
  cl_assert(phone_ui_handle_incoming_call_fake.arg0_val == &s_number);

  phone_call_answer();
  cl_assert_equal_i(bt_handsfree_answer_fake.call_count, 1);
}

void test_phone_call_handsfree__call_only_another_source_tells(void) {
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 0);

  // Hands-free had its time
  prv_fire_timer();
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 1);
  cl_assert(phone_ui_handle_incoming_call_fake.arg0_val == &s_ancs_caller);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.arg2_val, PhoneCallSource_ANCS);
  cl_assert_equal_i(s_destroyed, 1);

  // It is answered where it came from, and what hands-free tells is left out
  prv_put_handsfree(PhoneEventType_Disconnect, nullptr);
  cl_assert_equal_i(phone_ui_handle_call_end_fake.call_count, 0);
  phone_call_answer();
  cl_assert_equal_i(ancs_perform_action_fake.call_count, 1);
  cl_assert_equal_i(bt_handsfree_answer_fake.call_count, 0);
}

void test_phone_call_handsfree__held_call_that_stops_ringing(void) {
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);

  // Another notification that goes is not the call
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_OTHER_UID, nullptr);
  cl_assert(s_timer_cb != nullptr);

  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  cl_assert(s_timer_cb == nullptr);
  cl_assert_equal_i(s_destroyed, 1);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 0);
  cl_assert_equal_i(phone_ui_handle_call_hide_fake.call_count, 0);

  // A call hands-free tells next has nothing of it
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  cl_assert_equal_i(phone_ui_handle_caller_id_fake.call_count, 0);
}

void test_phone_call_handsfree__not_connected(void) {
  s_handsfree_connected = false;

  // As without hands-free
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.call_count, 1);
  cl_assert_equal_i(phone_ui_handle_incoming_call_fake.arg2_val, PhoneCallSource_ANCS);
  cl_assert(s_timer_cb == nullptr);

  phone_call_answer();
  cl_assert_equal_i(ancs_perform_action_fake.call_count, 1);
}
