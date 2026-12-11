/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>

#include <fake_sys_work.h>
#include <fff.h>
#include <pbl_test.h>

extern void health_sync_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *msg,
                                              size_t len);

#define SESSION ((struct pbl_pp_session *)0x1234)

FAKE_VALUE_FUNC(int, pbl_pp_send, struct pbl_pp_session *, uint16_t, const uint8_t *, size_t,
                uint32_t);
FAKE_VALUE_FUNC(bool, activity_tracking_on);
FAKE_VOID_FUNC(activity_algorithm_send_minutes);
FAKE_VOID_FUNC(dls_send_all_sessions);

static uint8_t s_reply[2];

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return SESSION;
}

static int prv_send(struct pbl_pp_session *session, uint16_t endpoint, const uint8_t *data,
                    size_t length, uint32_t timeout_ms) {
  pbl_test_assert_ptr_eq(session, SESSION);
  pbl_test_assert_eq(endpoint, PBL_PP_ENDPOINT_HEALTH_SYNC);
  pbl_test_assert_eq(length, sizeof(s_reply));
  memcpy(s_reply, data, length);
  return 0;
}

PBL_TEST_SETUP(health_sync_endpoint) {
  RESET_FAKE(pbl_pp_send);
  RESET_FAKE(activity_tracking_on);
  RESET_FAKE(activity_algorithm_send_minutes);
  RESET_FAKE(dls_send_all_sessions);
  FFF_RESET_HISTORY();
  pbl_pp_send_fake.custom_fake = prv_send;
  memset(s_reply, 0, sizeof(s_reply));
}

PBL_TEST_TEARDOWN(health_sync_endpoint) {
  fake_sys_work_callbacks_cleanup();
}

PBL_TEST(health_sync_endpoint, sync_with_activity_tracking) {
  activity_tracking_on_fake.return_val = true;
  const uint8_t msg[] = {0x01, 0x10, 0x0e, 0x00, 0x00};
  health_sync_protocol_msg_callback(SESSION, msg, sizeof(msg));

  // Deferred to the system work queue
  pbl_test_assert_eq(dls_send_all_sessions_fake.call_count, 0);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert_eq(activity_algorithm_send_minutes_fake.call_count, 1);
  pbl_test_assert_eq(dls_send_all_sessions_fake.call_count, 1);
  // The minutes go out before the data logging sessions, then the ACK
  pbl_test_assert_ptr_eq(fff.call_history[1], (void *)activity_algorithm_send_minutes);
  pbl_test_assert_ptr_eq(fff.call_history[2], (void *)dls_send_all_sessions);
  pbl_test_assert_ptr_eq(fff.call_history[3], (void *)pbl_pp_send);
  pbl_test_assert_eq(s_reply[0], 0x11);
  pbl_test_assert_eq(s_reply[1], 0x01);
}

PBL_TEST(health_sync_endpoint, sync_without_activity_tracking) {
  activity_tracking_on_fake.return_val = false;
  const uint8_t msg[] = {0x01, 0, 0, 0, 0, 0xaa};
  health_sync_protocol_msg_callback(SESSION, msg, sizeof(msg));
  fake_sys_work_callbacks_invoke_pending();

  pbl_test_assert_eq(activity_algorithm_send_minutes_fake.call_count, 0);
  pbl_test_assert_eq(dls_send_all_sessions_fake.call_count, 1);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  pbl_test_assert_eq(s_reply[1], 0x01);
}

PBL_TEST(health_sync_endpoint, truncated_sync) {
  const uint8_t msg[] = {0x01, 0, 0, 0};
  health_sync_protocol_msg_callback(SESSION, msg, sizeof(msg));
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
}

PBL_TEST(health_sync_endpoint, empty) {
  // Only the length may be looked at
  health_sync_protocol_msg_callback(SESSION, nullptr, 0);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
}

PBL_TEST(health_sync_endpoint, unknown_command) {
  const uint8_t msg[] = {0x11, 0x01, 0, 0, 0};
  health_sync_protocol_msg_callback(SESSION, msg, sizeof(msg));
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 0);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
}
