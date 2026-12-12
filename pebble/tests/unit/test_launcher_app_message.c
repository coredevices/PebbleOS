/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/util/uuid.h>

#include <pbl_test.h>
#include <pebble/applib/app_message/app_message_internal.h>
#include <pebble/applib/dict.h>
#include <pebble/process_management/app_run_state.h>
#include <process_management/launcher_app_message.h>

extern void launcher_app_message_reset(void);
extern void launcher_app_message_protocol_msg_callback_deprecated(struct pbl_pp_session *session,
                                                                  const uint8_t *data,
                                                                  size_t length);

// Fakes
////////////////////////////////////
#include <fake_app_manager.h>
#include <fake_pbl_malloc.h>
#include <fake_session.h>
#include <fake_sys_work.h>

// Stubs
////////////////////////////////////

AppRunStateCommand s_last_cmd;

struct fake_transport *s_transport;
struct pbl_pp_session *s_session;

#define APP_UUID_RAW \
  0x13, 0xEC, 0xC6, 0x7C, 0xCC, 0xB4, 0x4A, 0x96, 0x9E, 0xA7, 0x50, 0xE5, 0x09, 0xCA, 0xF7, 0x3A

#define RUN_STATE_KEY   (1)
#define STATE_FETCH_KEY (2)
#define INVALID_KEY     (0xffffffff)

#define RUNNING     (1)
#define NOT_RUNNING (0)

#define TRANSACTION_ID (0xA5)

#define assert_ack(ack)                                                            \
  fake_comm_session_process_send_next();                                           \
  const AppMessageAck ack_message = {                                              \
    .header = {                                                                    \
      .command = ack ? CMD_ACK : CMD_NACK,                                         \
      .transaction_id = TRANSACTION_ID,                                            \
    },                                                                             \
  };                                                                               \
  fake_transport_assert_sent(s_transport, 0, PBL_PP_ENDPOINT_LAUNCHER_APP_MESSAGE, \
                             (const uint8_t *)&ack_message, sizeof(ack_message));

void app_run_state_command(struct pbl_pp_session *session, AppRunStateCommand cmd,
                           const Uuid *uuid) {
  s_last_cmd = cmd;
  Uuid expected_uuid = {APP_UUID_RAW};
  pbl_test_assert_eq((bool)(uuid), (bool)(&expected_uuid));
  if (cmd == APP_RUN_STATE_STATUS_COMMAND) {
    launcher_app_message_send_app_state_deprecated(uuid, RUNNING);
  }
}

// Helpers
////////////////////////////////////

static const uint8_t *prv_build_push_message(uint32_t key, uint8_t value, uint32_t *size) {
  // Using static buffer is OK because tests are single-threaded
  static uint8_t buffer[sizeof(AppMessagePush) + sizeof(Tuple) + sizeof(uint8_t)];
  AppMessagePush *push_message = (AppMessagePush *)buffer;

  *push_message = (const AppMessagePush){
    .header =
        {
          .command = 0x01, // Push
          .transaction_id = TRANSACTION_ID,
        },
    .uuid = {APP_UUID_RAW},
  };

  *size = sizeof(Dictionary) + sizeof(Tuple) + sizeof(uint8_t);
  const Tuplet tuplet = TupletInteger(key, value);
  pbl_test_assert_eq(DICT_OK, dict_serialize_tuplets_to_buffer(
                                  &tuplet, 1, (uint8_t *)&push_message->dictionary, size));

  // Including sizeof(AppMessagePush):
  *size = sizeof(buffer);
  return buffer;
}

static void prv_receive(uint32_t key, uint8_t value) {
  uint32_t length = 0;
  const uint8_t *msg = prv_build_push_message(key, value, &length);
  launcher_app_message_protocol_msg_callback_deprecated(s_session, msg, length);
}

// Tests
////////////////////////////////////

PBL_TEST_SETUP(launcher_app_message) {
  launcher_app_message_reset();
  s_last_cmd = APP_RUN_STATE_INVALID_COMMAND;
  fake_comm_session_init();
  s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
  s_session = fake_transport_set_connected(s_transport, true /* connected */);
}

PBL_TEST_TEARDOWN(launcher_app_message) {
  fake_transport_destroy(s_transport);
  s_transport = nullptr;
  s_session = nullptr;
  fake_comm_session_cleanup();
  fake_sys_work_callbacks_cleanup();
}

PBL_TEST(launcher_app_message, ingore_too_short_message) {
  uint8_t too_short = 0;
  launcher_app_message_protocol_msg_callback_deprecated(s_session, &too_short, sizeof(too_short));
  fake_comm_session_process_send_next();
  fake_transport_assert_nothing_sent(s_transport);
}

PBL_TEST(launcher_app_message, receive_unknown_key) {
  prv_receive(INVALID_KEY, 0);
  assert_ack(false);
}

PBL_TEST(launcher_app_message, receive_push_start) {
  prv_receive(RUN_STATE_KEY, RUNNING);
  assert_ack(true);
  pbl_test_assert_eq(APP_RUN_STATE_RUN_COMMAND, s_last_cmd);
}

PBL_TEST(launcher_app_message, receive_push_stop) {
  prv_receive(RUN_STATE_KEY, NOT_RUNNING);
  assert_ack(true);
  pbl_test_assert_eq(APP_RUN_STATE_STOP_COMMAND, s_last_cmd);
}

PBL_TEST(launcher_app_message, receive_push_fetch_request) {
  prv_receive(STATE_FETCH_KEY, RUNNING);
  assert_ack(true);
  pbl_test_assert_eq(APP_RUN_STATE_STATUS_COMMAND, s_last_cmd);
}

PBL_TEST(launcher_app_message, ignore_acks) {
  const AppMessageAck ack_message = {
    .header = {
      .command = CMD_ACK,
      .transaction_id = TRANSACTION_ID,
    },
  };
  launcher_app_message_protocol_msg_callback_deprecated(s_session, (const uint8_t *)&ack_message,
                                                        sizeof(ack_message));
  fake_comm_session_process_send_next();
  fake_transport_assert_nothing_sent(s_transport);
}

PBL_TEST(launcher_app_message, send_app_state) {
  Uuid uuid = {APP_UUID_RAW};
  bool running = true;
  launcher_app_message_send_app_state_deprecated(&uuid, running);

  // Even though the Launcher App Message documentation states that the value is a uint8_t,
  // the original implementation used uint32_t for the outbound pushes... Let's keep that "bug":
  uint8_t buffer[sizeof(AppMessagePush) + sizeof(Tuple) + sizeof(uint32_t)];
  AppMessagePush *push_message = (AppMessagePush *)buffer;

  *push_message = (const AppMessagePush){
    .header =
        {
          .command = CMD_PUSH,
          .transaction_id = 0,
        },
    .uuid = {APP_UUID_RAW},
  };

  uint32_t size = sizeof(Dictionary) + sizeof(Tuple) + sizeof(uint32_t);
  const Tuplet tuplet = TupletInteger(RUN_STATE_KEY, (uint32_t)(running ? RUNNING : NOT_RUNNING));
  PBL_ASSERTN(DICT_OK == dict_serialize_tuplets_to_buffer(
                             &tuplet, 1, (uint8_t *)&push_message->dictionary, &size));
  fake_comm_session_process_send_next();
  fake_transport_assert_sent(s_transport, 0, PBL_PP_ENDPOINT_LAUNCHER_APP_MESSAGE, buffer,
                             sizeof(buffer));
}
