/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/pp/session.h>
#include <pbl/util/testing.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/services/bluetooth/handsfree.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/notifications/alerts.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/phone_call_util.h>

extern PBL_T_STATIC void prv_handle_phone_event(void *data);

///////////////////////////////////////////////////////////
// Stubs
///////////////////////////////////////////////////////////

static bool s_quiet;

bool alerts_should_notify_for_type(AlertType type) {
  return !s_quiet;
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

// During dial submission the ring timer briefly overlaps the preview deadline.
static EventedTimerCallback s_preview_cb;
static EventedTimerCallback s_timer_cb;
static uint32_t s_timeout_ms;

EventedTimerID evented_timer_register(uint32_t timeout_ms, bool repeating,
                                      EventedTimerCallback callback, void *callback_data) {
  if (timeout_ms == 20000) {
    pbl_test_assert(!s_preview_cb);
    s_preview_cb = callback;
    s_timeout_ms = timeout_ms;
    return 2;
  }
  pbl_test_assert(s_timer_cb == nullptr);
  s_timeout_ms = timeout_ms;
  s_timer_cb = callback;
  return 1;
}

void evented_timer_cancel(EventedTimerID timer) {
  if (timer == 2) {
    s_preview_cb = nullptr;
  } else if (timer != EVENTED_TIMER_INVALID_ID) {
    s_timer_cb = nullptr;
  }
}

static void prv_fire_timer(void) {
  EventedTimerCallback cb = s_timer_cb ? s_timer_cb : s_preview_cb;
  s_preview_cb = nullptr;

  pbl_test_assert(cb != nullptr);
  s_timer_cb = nullptr;
  cb(nullptr);
}

static bool s_handsfree_connected;

bool bt_handsfree_is_connected(void) {
  return s_handsfree_connected;
}

bool bt_handsfree_can_dial(void) {
  return s_handsfree_connected;
}

FAKE_VALUE_FUNC(bool, bt_handsfree_call_request, HandsfreeRequest);

bool bt_handsfree_is_on_demand(void) {
  return bt_handsfree_call_request_fake.return_val;
}
FAKE_VALUE_FUNC(int, bt_handsfree_dial, const char *);
FAKE_VALUE_FUNC(int, bt_handsfree_answer);
FAKE_VALUE_FUNC(int, bt_handsfree_hangup);
FAKE_VOID_FUNC(ancs_perform_action, uint32_t, uint8_t);
FAKE_VOID_FUNC(ancs_phone_call_temporarily_block_missed_calls);
bool bt_handsfree_is_enabled(void) {
  return true;
}

FAKE_VOID_FUNC(pp_check_headset, uint32_t);
FAKE_VOID_FUNC(pp_answer_call, uint32_t);
FAKE_VOID_FUNC(pp_decline_call, uint32_t);

FAKE_VOID_FUNC(phone_ui_handle_incoming_call, PebblePhoneCaller *, bool, PhoneCallSource);
FAKE_VOID_FUNC(phone_ui_handle_dialing);
FAKE_VOID_FUNC(phone_ui_handle_outgoing_call, PebblePhoneCaller *, bool);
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
  PebblePhoneEvent phone_event = {
    .type = type,
    .source = source,
    .call_identifier = call_identifier,
    .caller = caller,
  };
  prv_handle_phone_event(&phone_event);
}

static void prv_put_handsfree(PhoneEventType type, PebblePhoneCaller *caller) {
  prv_put(type, PhoneCallSource_Handsfree, 0, caller);
}

static void prv_reset_fakes(void) {
  RESET_FAKE(bt_handsfree_call_request);
  RESET_FAKE(bt_handsfree_dial);
  RESET_FAKE(bt_handsfree_answer);
  RESET_FAKE(bt_handsfree_hangup);
  RESET_FAKE(ancs_perform_action);
  RESET_FAKE(ancs_phone_call_temporarily_block_missed_calls);
  RESET_FAKE(pp_check_headset);
  RESET_FAKE(pp_answer_call);
  RESET_FAKE(pp_decline_call);
  RESET_FAKE(phone_ui_handle_incoming_call);
  RESET_FAKE(phone_ui_handle_dialing);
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

PBL_TEST_SETUP(phone_call_handsfree) {
  s_quiet = false;
  phone_call_service_init();
  s_handsfree_connected = true;
  s_destroyed = 0;
  prv_reset_fakes();
}

PBL_TEST_TEARDOWN(phone_call_handsfree) {
  // Leaves no call in progress and nothing held for the next test
  prv_put_handsfree(PhoneEventType_Disconnect, nullptr);
  prv_put(PhoneEventType_Disconnect, PhoneCallSource_PP, 0, nullptr);
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  s_timer_cb = nullptr;
}

PBL_TEST(phone_call_handsfree, call_answered_on_the_watch) {
  // Without the mobile app, which hands-free does not need
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert(phone_ui_handle_incoming_call_fake.arg0_val == &s_number);
  pbl_test_assert(phone_ui_handle_incoming_call_fake.arg1_val);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.arg2_val, PhoneCallSource_Handsfree);
  pbl_test_assert_eq(s_destroyed, 1);

  phone_call_answer();
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 1);
  pbl_test_assert_eq(pp_answer_call_fake.call_count, 0);
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 0);

  // The call goes on here, and can be hung up
  prv_put_handsfree(PhoneEventType_Start, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_start_fake.call_count, 1);
  pbl_test_assert(phone_ui_handle_call_start_fake.arg0_val);

  // It ended: it was not declined
  prv_put_handsfree(PhoneEventType_End, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 1);
  pbl_test_assert(phone_ui_handle_call_end_fake.arg0_val);
  pbl_test_assert(!phone_ui_handle_call_end_fake.arg1_val);
}

PBL_TEST(phone_call_handsfree, call_hung_up_on_the_watch) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  phone_call_answer();
  prv_put_handsfree(PhoneEventType_Start, nullptr);

  phone_call_decline();
  pbl_test_assert_eq(bt_handsfree_hangup_fake.call_count, 1);
  pbl_test_assert_eq(pp_decline_call_fake.call_count, 0);

  // What the phone then tells is of no call
  prv_put_handsfree(PhoneEventType_End, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, call_declined_on_the_watch) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);

  phone_call_decline();
  pbl_test_assert_eq(bt_handsfree_hangup_fake.call_count, 1);
  pbl_test_assert_eq(ancs_phone_call_temporarily_block_missed_calls_fake.call_count, 1);

  prv_put_handsfree(PhoneEventType_Hide, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_hide_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, call_that_stops_ringing) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);

  prv_put_handsfree(PhoneEventType_Hide, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_hide_fake.call_count, 1);

  // The next one is shown
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 2);
}

PBL_TEST(phone_call_handsfree, hands_free_lost_during_a_call) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  phone_call_answer();
  prv_put_handsfree(PhoneEventType_Start, nullptr);

  prv_put_handsfree(PhoneEventType_Disconnect, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 1);
  pbl_test_assert(!phone_ui_handle_call_end_fake.arg0_val);
  pbl_test_assert(phone_ui_handle_call_end_fake.arg1_val);
}

PBL_TEST(phone_call_handsfree, who_calls) {
  prv_put_handsfree(PhoneEventType_Incoming, nullptr);

  // The number, and then the name
  prv_put_handsfree(PhoneEventType_CallerID, &s_number);
  pbl_test_assert_eq(phone_ui_handle_caller_id_fake.call_count, 1);
  pbl_test_assert(phone_ui_handle_caller_id_fake.arg0_val == &s_number);
  prv_put_handsfree(PhoneEventType_CallerID, &s_named);
  pbl_test_assert_eq(phone_ui_handle_caller_id_fake.call_count, 2);
  pbl_test_assert(phone_ui_handle_caller_id_fake.arg0_val == &s_named);
}

PBL_TEST(phone_call_handsfree, another_source_tells_the_call_first) {
  // It waits for hands-free
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 0);
  pbl_test_assert_eq(s_destroyed, 0);
  pbl_test_assert(s_timer_cb != nullptr);

  // Which shows the call, with who calls as the other source told
  prv_put_handsfree(PhoneEventType_Incoming, nullptr);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.arg2_val, PhoneCallSource_Handsfree);
  pbl_test_assert_eq(phone_ui_handle_caller_id_fake.call_count, 1);
  pbl_test_assert(phone_ui_handle_caller_id_fake.arg0_val == &s_ancs_caller);
  pbl_test_assert_eq(s_destroyed, 1);
  pbl_test_assert(s_timer_cb == nullptr);

  // A number does not replace it, a name does
  prv_put_handsfree(PhoneEventType_CallerID, &s_number);
  pbl_test_assert_eq(phone_ui_handle_caller_id_fake.call_count, 1);
  prv_put_handsfree(PhoneEventType_CallerID, &s_named);
  pbl_test_assert_eq(phone_ui_handle_caller_id_fake.call_count, 2);

  // The call is answered over hands-free
  phone_call_answer();
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 1);
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, another_source_tells_the_call_later) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);

  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert_eq(phone_ui_handle_caller_id_fake.call_count, 1);
  pbl_test_assert(phone_ui_handle_caller_id_fake.arg0_val == &s_ancs_caller);
  pbl_test_assert(s_timer_cb == nullptr);

  // The rest of what it tells is left out: hands-free tells how the call goes
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  prv_put(PhoneEventType_End, PhoneCallSource_PP, 0, nullptr);
  prv_put(PhoneEventType_Start, PhoneCallSource_PP, 0, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_hide_fake.call_count, 0);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 0);
  pbl_test_assert_eq(phone_ui_handle_call_start_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, another_source_tells_a_call_that_waits) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_named);
  prv_put_handsfree(PhoneEventType_Start, nullptr);

  // Who calls is not who the call in course is with
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert_eq(phone_ui_handle_caller_id_fake.call_count, 0);
  pbl_test_assert_eq(s_destroyed, 2);
  pbl_test_assert(s_timer_cb == nullptr);
}

PBL_TEST(phone_call_handsfree, call_that_waited_rings_once_the_other_ends) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_named);
  prv_put_handsfree(PhoneEventType_Start, nullptr);

  prv_put_handsfree(PhoneEventType_End, nullptr);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 1);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 2);
  pbl_test_assert(phone_ui_handle_incoming_call_fake.arg0_val == &s_number);

  phone_call_answer();
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 1);
}

PBL_TEST(phone_call_handsfree, call_only_another_source_tells) {
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 0);

  // Hands-free had its time
  prv_fire_timer();
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert(phone_ui_handle_incoming_call_fake.arg0_val == &s_ancs_caller);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.arg2_val, PhoneCallSource_ANCS);
  pbl_test_assert_eq(s_destroyed, 1);

  // It is answered where it came from, and what hands-free tells is left out
  prv_put_handsfree(PhoneEventType_Disconnect, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 0);
  phone_call_answer();
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 1);
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, held_call_that_stops_ringing) {
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);

  // Another notification that goes is not the call
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_OTHER_UID, nullptr);
  pbl_test_assert(s_timer_cb != nullptr);

  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  pbl_test_assert(s_timer_cb == nullptr);
  pbl_test_assert_eq(s_destroyed, 1);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 0);
  pbl_test_assert_eq(phone_ui_handle_call_hide_fake.call_count, 0);

  // A call hands-free tells next has nothing of it
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(phone_ui_handle_caller_id_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, not_connected) {
  s_handsfree_connected = false;

  // As without hands-free
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_ancs_caller);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.arg2_val, PhoneCallSource_ANCS);
  pbl_test_assert(s_timer_cb == nullptr);

  phone_call_answer();
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 1);
}

static void prv_wake(PhoneCallSource source) {
  s_handsfree_connected = false;
  bt_handsfree_call_request_fake.return_val = true;
  prv_put(PhoneEventType_Incoming, source, 1, &s_named);
  pbl_test_assert(bt_handsfree_call_request_fake.arg0_val);
  pbl_test_assert_eq(s_timeout_ms, 60000);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
}

PBL_TEST(phone_call_handsfree, headset_when_handsfree_rings_first) {
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(pp_check_headset_fake.call_count, 0);
  prv_put(PhoneEventType_Incoming, PhoneCallSource_PP, 42, &s_named);
  pbl_test_assert_eq(pp_check_headset_fake.call_count, 1);
  prv_put(PhoneEventType_HeadsetAvailable, PhoneCallSource_PP, pp_check_headset_fake.arg0_val,
          nullptr);
  pbl_test_assert(phone_call_answer());
  pbl_test_assert_eq(pp_answer_call_fake.call_count, 1);
  pbl_test_assert_eq(pp_answer_call_fake.arg0_val, 42);
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, removed_notification_cannot_answer) {
  prv_wake(PhoneCallSource_ANCS);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  prv_put(PhoneEventType_HeadsetAvailable, PhoneCallSource_PP, pp_check_headset_fake.arg0_val,
          nullptr);
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  phone_call_answer();
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 0);
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 1);
}

PBL_TEST(phone_call_handsfree, headset_before_takeover) {
  prv_wake(PhoneCallSource_PP);
  prv_put(PhoneEventType_HeadsetAvailable, PhoneCallSource_PP, pp_check_headset_fake.arg0_val,
          nullptr);
  pbl_test_assert(!phone_call_has_audio_control());
  // Keep the link for hangup and transfers, but answer through CoreApp.
  pbl_test_assert(bt_handsfree_call_request_fake.arg0_val);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert(phone_call_answer());
  pbl_test_assert_eq(pp_answer_call_fake.call_count, 1);
  pbl_test_assert_eq(pp_answer_call_fake.arg0_val, 1);
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, headset_after_takeover) {
  prv_wake(PhoneCallSource_ANCS);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  prv_put(PhoneEventType_HeadsetAvailable, PhoneCallSource_PP, pp_check_headset_fake.arg0_val,
          nullptr);
  pbl_test_assert(phone_call_answer());
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 1);
  pbl_test_assert_eq(ancs_perform_action_fake.arg0_val, ANCS_CALL_UID);
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 0);
  prv_put_handsfree(PhoneEventType_Start, nullptr);
  pbl_test_assert(phone_call_has_audio_control());
  phone_call_decline();
  pbl_test_assert(!phone_call_has_audio_control());
  pbl_test_assert_eq(bt_handsfree_hangup_fake.call_count, 1);
}

PBL_TEST(phone_call_handsfree, old_headset_reply_cannot_change_next_answer) {
  prv_wake(PhoneCallSource_ANCS);
  uint32_t token = pp_check_headset_fake.arg0_val;
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  prv_reset_fakes();
  prv_wake(PhoneCallSource_ANCS);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  prv_put(PhoneEventType_HeadsetAvailable, PhoneCallSource_PP, token, nullptr);
  phone_call_answer();
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 1);
}

PBL_TEST(phone_call_handsfree, wake_for_incoming_call) {
  prv_wake(PhoneCallSource_ANCS);
  s_handsfree_connected = true;
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert(phone_call_answer());
  pbl_test_assert_eq(bt_handsfree_answer_fake.call_count, 1);
  prv_put_handsfree(PhoneEventType_Start, nullptr);
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, 1, nullptr);
  pbl_test_assert(s_timer_cb == nullptr);
  pbl_test_assert(bt_handsfree_call_request_fake.arg0_val);
  prv_put_handsfree(PhoneEventType_End, nullptr);
  pbl_test_assert(!bt_handsfree_call_request_fake.arg0_val);
}

PBL_TEST(phone_call_handsfree, end_during_wake) {
  prv_wake(PhoneCallSource_PP);
  prv_put(PhoneEventType_End, PhoneCallSource_PP, 2, nullptr);
  pbl_test_assert(bt_handsfree_call_request_fake.arg0_val);
  prv_put(PhoneEventType_End, PhoneCallSource_PP, 1, nullptr);
  pbl_test_assert(s_timer_cb == nullptr);
  pbl_test_assert(!bt_handsfree_call_request_fake.arg0_val);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
}

PBL_TEST(phone_call_handsfree, duplicate_ring_does_not_extend_timeout) {
  prv_wake(PhoneCallSource_ANCS);
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, 1, &s_named);
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, 2, nullptr);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.call_count, 1);
  prv_fire_timer();
  pbl_test_assert(!bt_handsfree_call_request_fake.arg0_val);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 1);
}

PBL_TEST(phone_call_handsfree, answered_on_phone_while_paging) {
  prv_wake(PhoneCallSource_PP);
  prv_put(PhoneEventType_Start, PhoneCallSource_PP, 1, nullptr);
  pbl_test_assert(s_timer_cb == nullptr);
  pbl_test_assert(!bt_handsfree_call_request_fake.arg0_val);
}

PBL_TEST(phone_call_handsfree, decline_while_paging) {
  prv_wake(PhoneCallSource_ANCS);
  phone_call_decline();
  pbl_test_assert(s_timer_cb == nullptr);
  pbl_test_assert(!bt_handsfree_call_request_fake.arg0_val);
}

PBL_TEST(phone_call_handsfree, replacement_ancs_uid_keeps_original_deadline) {
  prv_wake(PhoneCallSource_ANCS);
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, 2, &s_named);
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, 1, nullptr);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.call_count, 1);
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, 2, nullptr);
  pbl_test_assert(!bt_handsfree_call_request_fake.arg0_val);
  pbl_test_assert(s_timer_cb == nullptr);
}

PBL_TEST(phone_call_handsfree, handsfree_ring_does_not_cancel_deadline) {
  prv_wake(PhoneCallSource_PP);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  prv_fire_timer();
  pbl_test_assert(!bt_handsfree_call_request_fake.arg0_val);
  pbl_test_assert_eq(bt_handsfree_hangup_fake.call_count, 0);
}

static void prv_callback(void) {
  s_handsfree_connected = false;
  bt_handsfree_call_request_fake.return_val = true;
  prv_put(PhoneEventType_Outgoing, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_named);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Callback);
  pbl_test_assert_eq(s_timeout_ms, 60000);
  pbl_test_assert(phone_ui_handle_outgoing_call_fake.arg1_val);
  pbl_test_assert_eq(phone_ui_handle_dialing_fake.call_count, 0);
  pbl_test_assert_eq(ancs_perform_action_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, callback_hangup_while_dialing) {
  prv_callback();
  prv_put(PhoneEventType_Hide, PhoneCallSource_ANCS, ANCS_CALL_UID, nullptr);
  s_handsfree_connected = true;
  prv_put_handsfree(PhoneEventType_Outgoing, nullptr);
  pbl_test_assert_eq(phone_ui_handle_dialing_fake.call_count, 1);
  phone_call_decline();
  pbl_test_assert_eq(bt_handsfree_hangup_fake.call_count, 1);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
  pbl_test_assert(s_timer_cb == nullptr);
}

PBL_TEST(phone_call_handsfree, callback_already_active_when_connected) {
  prv_callback();
  s_handsfree_connected = true;
  prv_put_handsfree(PhoneEventType_Start, nullptr);
  pbl_test_assert(s_timer_cb == nullptr);
  pbl_test_assert(phone_ui_handle_call_start_fake.arg0_val);
  prv_put_handsfree(PhoneEventType_End, nullptr);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
}

PBL_TEST(phone_call_handsfree, callback_timeout_ignores_late_dialing) {
  prv_callback();
  prv_fire_timer();
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
  prv_put_handsfree(PhoneEventType_Outgoing, nullptr);
  pbl_test_assert_eq(phone_ui_handle_dialing_fake.call_count, 0);
  pbl_test_assert_eq(bt_handsfree_hangup_fake.call_count, 0);
}

PBL_TEST(phone_call_handsfree, incoming_during_callback_setup) {
  prv_callback();
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  prv_put_handsfree(PhoneEventType_Hide, nullptr);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
}

PBL_TEST(phone_call_handsfree, dial_requires_confirmation) {
  bt_handsfree_call_request_fake.return_val = true;
  s_handsfree_connected = false;
  phone_call_prepare_dial(true);
  pbl_test_assert(!phone_call_dial_ready());
  s_handsfree_connected = true;
  pbl_test_assert(phone_call_dial_ready());
  pbl_test_assert_eq(bt_handsfree_dial_fake.call_count, 0);
  phone_call_dial(&s_named);
  phone_call_prepare_dial(false);
  phone_call_dial(&s_named);
  pbl_test_assert_eq(bt_handsfree_dial_fake.call_count, 1);
  pbl_test_assert_str_eq(bt_handsfree_dial_fake.arg0_val, s_named.number);
  pbl_test_assert_eq(s_timeout_ms, 60000);
  prv_put_handsfree(PhoneEventType_Outgoing, nullptr);
  pbl_test_assert_eq(phone_ui_handle_dialing_fake.call_count, 1);
  prv_put_handsfree(PhoneEventType_Start, nullptr);
  pbl_test_assert(s_timer_cb == nullptr);
  prv_put_handsfree(PhoneEventType_End, nullptr);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
}

PBL_TEST(phone_call_handsfree, cancelled_or_expired_preview_never_dials) {
  bt_handsfree_call_request_fake.return_val = true;
  phone_call_prepare_dial(true);
  phone_call_prepare_dial(false);
  pbl_test_assert(s_timer_cb == nullptr);
  phone_call_dial(&s_named);
  phone_call_prepare_dial(true);
  pbl_test_assert_eq(s_timeout_ms, 20000);
  prv_fire_timer();
  phone_call_dial(&s_named);
  pbl_test_assert_eq(bt_handsfree_dial_fake.call_count, 0);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
}

PBL_TEST(phone_call_handsfree, incoming_preempts_dial_preview) {
  bt_handsfree_call_request_fake.return_val = true;
  phone_call_prepare_dial(true);
  prv_put(PhoneEventType_Incoming, PhoneCallSource_ANCS, ANCS_CALL_UID, &s_number);
  phone_call_dial(&s_named);
  phone_call_prepare_dial(false);
  pbl_test_assert_eq(bt_handsfree_dial_fake.call_count, 0);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Incoming);
  pbl_test_assert_eq(s_timeout_ms, 60000);
}

PBL_TEST(phone_call_handsfree, dial_rejected) {
  bt_handsfree_dial_fake.return_val = -1;
  phone_call_prepare_dial(true);
  phone_call_dial(&s_named);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 1);
  pbl_test_assert(s_timer_cb == nullptr);
}

PBL_TEST(phone_call_handsfree, handsfree_incoming_during_review) {
  bt_handsfree_call_request_fake.return_val = true;
  phone_call_prepare_dial(true);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert(!phone_call_dial_ready());
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert_eq(s_timeout_ms, 60000);
  prv_put_handsfree(PhoneEventType_Hide, nullptr);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
}

PBL_TEST(phone_call_handsfree, quiet_time_keeps_outgoing_controls) {
  s_quiet = true;
  phone_call_prepare_dial(true);
  phone_call_dial(&s_named);
  prv_put(PhoneEventType_Start, PhoneCallSource_PP, 1, nullptr);
  prv_put_handsfree(PhoneEventType_Start, nullptr);
  prv_put(PhoneEventType_End, PhoneCallSource_PP, 1, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_start_fake.call_count, 1);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 0);
  prv_put_handsfree(PhoneEventType_End, nullptr);
  pbl_test_assert_eq(phone_ui_handle_call_end_fake.call_count, 1);
}

PBL_TEST(phone_call_handsfree, busy_confirmation_preserves_queued_incoming_call) {
  bt_handsfree_call_request_fake.return_val = true;
  bt_handsfree_dial_fake.return_val = -EBUSY;
  phone_call_prepare_dial(true);
  EventedTimerCallback deadline = s_preview_cb;
  phone_call_dial(&s_named);
  pbl_test_assert(phone_call_is_preparing_dial());
  pbl_test_assert(s_preview_cb == deadline);
  pbl_test_assert_eq(phone_ui_handle_outgoing_call_fake.call_count, 0);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.call_count, 1);
  prv_put_handsfree(PhoneEventType_Incoming, &s_number);
  pbl_test_assert_eq(phone_ui_handle_incoming_call_fake.call_count, 1);
  pbl_test_assert(!phone_call_is_preparing_dial());
  prv_put_handsfree(PhoneEventType_Hide, nullptr);
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
}

PBL_TEST(phone_call_handsfree, busy_dial_expires_without_retry) {
  bt_handsfree_call_request_fake.return_val = true;
  bt_handsfree_dial_fake.return_val = -EBUSY;
  phone_call_prepare_dial(true);
  phone_call_dial(&s_named);
  prv_fire_timer();
  pbl_test_assert_eq(bt_handsfree_dial_fake.call_count, 1);
  pbl_test_assert(!phone_call_is_preparing_dial());
  pbl_test_assert_eq(bt_handsfree_call_request_fake.arg0_val, HandsfreeRequest_Release);
}
