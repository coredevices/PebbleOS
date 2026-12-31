/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/pp/session.h>

#include <fake_session.h>
#include <fake_sys_work.h>
#include <pbl_test.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/phone_call_util.h>
#include <pebble/services/phone_pp.h>

extern void phone_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *iter,
                                        size_t length);

// Helpers
///////////////////////////////////////////////////////////

static const uint32_t expected_cookie = 0x877d41a;

static PebblePhoneEvent s_last_event;
static int s_num_events;

void phone_call_service_put_event(const PebblePhoneEvent *event) {
  s_last_event = *event;
  s_num_events++;
}

static void prv_assert_last_event(PhoneEventType subtype, bool check_cookie, bool check_name_number,
                                  const char *name, const char *number) {
  pbl_test_assert(s_num_events > 0);
  pbl_test_assert_eq(s_last_event.source, PhoneCallSource_PP);
  pbl_test_assert_eq(s_last_event.type, subtype);
  if (check_cookie) {
    pbl_test_assert_eq(s_last_event.call_identifier, expected_cookie);
  }
  if (check_name_number) {
    pbl_test_assert_str_eq(s_last_event.caller->name, name);
    pbl_test_assert_str_eq(s_last_event.caller->number, number);
  }
}

// Tests
///////////////////////////////////////////////////////////

static struct fake_transport *s_transport;
static struct pbl_pp_session *s_session;

PBL_TEST_SETUP(phone_pp) {
  s_last_event = (PebblePhoneEvent){};
  s_num_events = 0;
  fake_comm_session_init();
  s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
  s_session = fake_transport_set_connected(s_transport, true /* connected */);
  pp_get_phone_state_set_enabled(false);
}

PBL_TEST_TEARDOWN(phone_pp) {
  fake_comm_session_cleanup();
}

PBL_TEST(phone_pp, incoming_no_caller_id) {
  uint8_t pp_msg[] = {0x04, 0x1a, 0xd4, 0x77, 0x08, 0x00, 0x00};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  prv_assert_last_event(PhoneEventType_Incoming, true /* check_cookie */,
                        true /* check_name_number */, "Unknown", nullptr);
}

PBL_TEST(phone_pp, incoming_no_name) {
  uint8_t pp_msg[] = {0x04, 0x1a, 0xd4, 0x77, 0x08, 0x0d, 0x35, 0x35, 0x35, 0x2D,
                      0x35, 0x35, 0x35, 0x2D, 0x35, 0x35, 0x35, 0x35, 0x00, // "555-555-5555"
                      0x00};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  prv_assert_last_event(PhoneEventType_Incoming, true /* check_cookie */,
                        true /* check_name_number */, "", "555-555-5555");
}

PBL_TEST(phone_pp, incoming_no_number) {
  uint8_t pp_msg[] = {0x04, 0x1a, 0xd4, 0x77, 0x08, 0x00, 0x06,
                      0x42, 0x6F, 0x62, 0x62, 0x79, 0x00}; // "Bobby"
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  prv_assert_last_event(PhoneEventType_Incoming, true /* check_cookie */,
                        true /* check_name_number */, "Bobby", "");
}

PBL_TEST(phone_pp, incoming) {
  uint8_t pp_msg[] = {0x04, 0x1a, 0xd4, 0x77, 0x08, 0x0d, 0x35, 0x35, 0x35, 0x2D,
                      0x35, 0x35, 0x35, 0x2D, 0x35, 0x35, 0x35, 0x35, 0x00, // "555-555-5555"
                      0x06, 0x42, 0x6F, 0x62, 0x62, 0x79, 0x00};            // "Bobby"
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  prv_assert_last_event(PhoneEventType_Incoming, true /* check_cookie */,
                        true /* check_name_number */, "Bobby", "555-555-5555");
}

PBL_TEST(phone_pp, start) {
  uint8_t pp_msg[] = {0x08, 0x1a, 0xd4, 0x77, 0x08};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  prv_assert_last_event(PhoneEventType_Start, true /* check_cookie */,
                        false /* check_name_number */, nullptr, nullptr);
}

PBL_TEST(phone_pp, end) {
  uint8_t pp_msg[] = {0x09, 0x1a, 0xd4, 0x77, 0x08};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  prv_assert_last_event(PhoneEventType_End, true /* check_cookie */, false /* check_name_number */,
                        nullptr, nullptr);
}

// Hands the endpoint an exact-size heap copy, so that a read past the message is caught
static void prv_receive_exact_size(const uint8_t *msg, size_t length) {
  uint8_t *copy = malloc(length);
  memcpy(copy, msg, length);
  phone_protocol_msg_callback(s_session, copy, length);
  free(copy);
  fake_sys_work_callbacks_invoke_pending();
}

PBL_TEST(phone_pp, truncated_messages_are_ignored) {
  // "555-555-5555" and "Bobby", cut anywhere
  const uint8_t incoming[] = {0x04, 0x1a, 0xd4, 0x77, 0x08, 0x0d, 0x35, 0x35, 0x35,
                              0x2D, 0x35, 0x35, 0x35, 0x2D, 0x35, 0x35, 0x35, 0x35,
                              0x00, 0x06, 0x42, 0x6F, 0x62, 0x62, 0x79, 0x00};
  for (size_t length = 1; length < sizeof(incoming); length++) {
    prv_receive_exact_size(incoming, length);
  }
  // Number and name sizes with nothing behind them
  const uint8_t no_number[] = {0x04, 0x1a, 0xd4, 0x77, 0x08, 0xff};
  prv_receive_exact_size(no_number, sizeof(no_number));
  const uint8_t no_name[] = {0x04, 0x1a, 0xd4, 0x77, 0x08, 0x00, 0xff};
  prv_receive_exact_size(no_name, sizeof(no_name));

  // Start and end without their whole cookie
  const uint8_t start[] = {0x08, 0x1a, 0xd4, 0x77};
  const uint8_t end[] = {0x09, 0x1a, 0xd4, 0x77};
  for (size_t length = 1; length <= sizeof(start); length++) {
    prv_receive_exact_size(start, length);
    prv_receive_exact_size(end, length);
  }

  // State response whose last item is empty, or lacks its cookie
  pp_get_phone_state_set_enabled(true);
  const uint8_t empty_item[] = {0x83, 0x00};
  prv_receive_exact_size(empty_item, sizeof(empty_item));
  const uint8_t short_item[] = {0x83, 0x02, 0x08, 0x1a};
  prv_receive_exact_size(short_item, sizeof(short_item));

  pbl_test_assert_eq(s_num_events, 0);

  // The whole message is still taken
  prv_receive_exact_size(incoming, sizeof(incoming));
  prv_assert_last_event(PhoneEventType_Incoming, true /* check_cookie */,
                        true /* check_name_number */, "Bobby", "555-555-5555");
}

static void prv_assert_answer_call_sent_cb(uint16_t endpoint_id, const uint8_t *data,
                                           unsigned int data_length) {
  uint8_t expected_answer_msg[] = {0x01, 0x1a, 0xd4, 0x77, 0x08};
  pbl_test_assert_eq(sizeof(expected_answer_msg), data_length);
  pbl_test_assert_eq(memcmp(expected_answer_msg, data, sizeof(expected_answer_msg)), 0);
}

static void prv_check_headset_sent(uint16_t endpoint_id, const uint8_t *data, unsigned int length) {
  const uint8_t expected[] = {0x0a, 0x1a, 0xd4, 0x77, 0x08};
  pbl_test_assert_eq(length, sizeof(expected));
  pbl_test_assert_eq(memcmp(expected, data, length), 0);
}

static uint8_t s_token[4];

static void prv_capture_query(uint16_t endpoint_id, const uint8_t *data, unsigned int length) {
  pbl_test_assert_eq(length, 5);
  pbl_test_assert_eq(data[0], 0x0b);
  memcpy(s_token, data + 1, 4);
}

static void prv_capture_transfer(uint16_t endpoint_id, const uint8_t *data, unsigned int length) {
  const uint8_t expected[] = {0x0d, 1, 2, 3, 4};
  pbl_test_assert_eq(length, sizeof(expected));
  pbl_test_assert_eq(memcmp(data, expected, length), 0);
}

PBL_TEST(phone_pp, active_audio_routes) {
  fake_transport_set_sent_cb(s_transport, prv_capture_query);
  pp_request_audio_routes();
  fake_comm_session_process_send_next();
  uint8_t report[] = {0x8b, 0, 0, 0, 0, 1, 2, 3, 4, 1, 4, 'B', 'u', 'd', 's'};
  memcpy(report + 1, s_token, 4);
  phone_protocol_msg_callback(s_session, report, sizeof(report) - 1);
  pbl_test_assert(!pp_audio_routes());
  phone_protocol_msg_callback(s_session, report, sizeof(report));
  pbl_test_assert(pp_audio_routes() && pp_audio_routes()->on_headset);
  pbl_test_assert_str_eq(pp_audio_routes()->headset, "Buds");
  fake_transport_set_sent_cb(s_transport, prv_capture_transfer);
  pbl_test_assert(pp_select_audio(true));
  fake_comm_session_process_send_next();
  fake_transport_set_sent_cb(s_transport, prv_capture_query);
  pp_request_audio_routes();
  fake_comm_session_process_send_next();
  phone_protocol_msg_callback(s_session, report, sizeof(report));
  pbl_test_assert(!pp_audio_routes());
  pbl_test_assert(!pp_select_audio(true));
}

PBL_TEST(phone_pp, headset_check) {
  fake_transport_set_sent_cb(s_transport, prv_check_headset_sent);
  pp_check_headset(expected_cookie);
  fake_comm_session_process_send_next();
  uint8_t reply[] = {0x8a, 0x1a, 0xd4, 0x77, 0x08};
  phone_protocol_msg_callback(s_session, reply, sizeof(reply) - 1);
  pbl_test_assert_eq(s_num_events, 0);
  phone_protocol_msg_callback(s_session, reply, sizeof(reply));
  prv_assert_last_event(PhoneEventType_HeadsetAvailable, true, false, nullptr, nullptr);
}

PBL_TEST(phone_pp, answer_call) {
  fake_transport_set_sent_cb(s_transport, prv_assert_answer_call_sent_cb);
  pp_answer_call(expected_cookie);
  fake_comm_session_process_send_next();
}

static void prv_assert_decline_call_sent_cb(uint16_t endpoint_id, const uint8_t *data,
                                            unsigned int data_length) {
  uint8_t expected_decline_msg[] = {0x02, 0x1a, 0xd4, 0x77, 0x08};
  pbl_test_assert_eq(sizeof(expected_decline_msg), data_length);
  pbl_test_assert_eq(memcmp(expected_decline_msg, data, sizeof(expected_decline_msg)), 0);
}

PBL_TEST(phone_pp, decline_call) {
  fake_transport_set_sent_cb(s_transport, prv_assert_decline_call_sent_cb);
  pp_decline_call(expected_cookie);
  fake_comm_session_process_send_next();
}

static void prv_assert_get_phone_call_state_sent_cb(uint16_t endpoint_id, const uint8_t *data,
                                                    unsigned int data_length) {
  uint8_t expected_request_msg[] = {0x03};
  pbl_test_assert_eq(sizeof(expected_request_msg), data_length);
  pbl_test_assert_eq(memcmp(expected_request_msg, data, sizeof(expected_request_msg)), 0);
}

PBL_TEST(phone_pp, get_phone_call_state_request) {
  fake_transport_set_sent_cb(s_transport, prv_assert_get_phone_call_state_sent_cb);
  pp_get_phone_state();
  fake_comm_session_process_send_next();
}

PBL_TEST(phone_pp, get_phone_call_state_response_no_calls) {
  pp_get_phone_state_set_enabled(true);
  uint8_t pp_msg[] = {0x83};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  prv_assert_last_event(PhoneEventType_End, false /* check_cookie */, false /* check_name_number */,
                        nullptr, nullptr);
}

PBL_TEST(phone_pp, get_phone_call_state_response_one_started_call) {
  pp_get_phone_state_set_enabled(true);
  uint8_t pp_msg[] = {0x83, 0x05, 0x08, 0x1a, 0xd4, 0x77, 0x08};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  prv_assert_last_event(PhoneEventType_Start, true /* check_cookie */,
                        false /* check_name_number */, nullptr, nullptr);
}

PBL_TEST(phone_pp, get_phone_call_state_response_two_started_calls) {
  pp_get_phone_state_set_enabled(true);
  uint8_t pp_msg[] = {0x83, 0x05, 0x12, 0x34, 0x45, 0x67, 0x89, 0x05, 0x08, 0x1a, 0xd4, 0x77, 0x08};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();
  // TODO: assert the first event as well
  prv_assert_last_event(PhoneEventType_Start, true /* check_cookie */,
                        false /* check_name_number */, nullptr, nullptr);
}

PBL_TEST(phone_pp, get_phone_call_state_response_disabled) {
  pp_get_phone_state_set_enabled(false);
  uint8_t pp_msg[] = {0x83};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  pbl_test_assert_eq(s_num_events, 0);
}

// Make sure we don't put an incoming call event to a state response - the incoming call state is
// only used for iOS 8 devices now and just causes trouble
PBL_TEST(phone_pp, get_phone_call_state_response_incoming) {
  pp_get_phone_state_set_enabled(true);
  uint8_t pp_msg[] = {0x83, 0x07, 0x04, 0x1a, 0xd4, 0x77, 0x08, 0x00, 0x00};
  phone_protocol_msg_callback(s_session, pp_msg, sizeof(pp_msg));
  fake_sys_work_callbacks_invoke_pending();

  // We shouldn't have emitted any event in this case
  pbl_test_assert_eq(s_num_events, 0);
}
