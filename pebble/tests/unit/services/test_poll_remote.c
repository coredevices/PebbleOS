/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>

#include <fake_sys_work.h>
#include <fake_work.h>
#include <fff.h>
#include <pbl_test.h>
#include <pebble/services/poll_remote.h>

extern void comm_poll_remote_protocol_msg_callback(struct pbl_pp_session *session,
                                                   const uint8_t *data, size_t length);

#define SESSION ((struct pbl_pp_session *)0x1234)

FAKE_VALUE_FUNC(int, pbl_pp_send, struct pbl_pp_session *, uint16_t, const uint8_t *, size_t,
                uint32_t);

static struct pbl_pp_session *s_session;
static uint8_t s_polls[16][2];

struct pbl_pp_session *pbl_pp_session_get_system(void) {
  return s_session;
}

static int prv_send(struct pbl_pp_session *session, uint16_t endpoint, const uint8_t *data,
                    size_t length, uint32_t timeout_ms) {
  pbl_test_assert_ptr_eq(session, SESSION);
  pbl_test_assert_eq(endpoint, PBL_PP_ENDPOINT_POLL_REMOTE);
  pbl_test_assert_eq(length, 2);
  pbl_test_assert_le(pbl_pp_send_fake.call_count, PBL_ARRAY_SIZE(s_polls));
  memcpy(s_polls[pbl_pp_send_fake.call_count - 1], data, length);
  return 0;
}

static void prv_minutes(uint32_t n) {
  for (uint32_t i = 0; i < n; i++) {
    fake_wallclock_work_advance(60, 1);
    fake_sys_work_callbacks_invoke_pending();
  }
}

static void prv_receive(const uint8_t *data, size_t length) {
  comm_poll_remote_protocol_msg_callback(SESSION, data, length);
}

PBL_TEST_SETUP(poll_remote) {
  RESET_FAKE(pbl_pp_send);
  pbl_pp_send_fake.custom_fake = prv_send;
  s_session = SESSION;
  memset(s_polls, 0, sizeof(s_polls));
  poll_remote_init();
}

PBL_TEST_TEARDOWN(poll_remote) {
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_MAIL, 0, 0);
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_DATA_SPOOLING, 0, 0);
  fake_sys_work_callbacks_cleanup();
  fake_wallclock_work_cleanup();
}

PBL_TEST(poll_remote, polls_at_max_interval) {
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_MAIL, 1, 3);
  prv_minutes(2);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
  prv_minutes(1);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  pbl_test_assert_eq(s_polls[0][0], 0x00);
  pbl_test_assert_eq(s_polls[0][1], POLL_REMOTE_SERVICE_MAIL);
  prv_minutes(3);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 2);
}

PBL_TEST(poll_remote, services_poll_independently) {
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_MAIL, 1, 2);
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_DATA_SPOOLING, 1, 3);
  prv_minutes(6);
  // Mail at 2, 4, 6; data spooling at 3, 6
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 5);
  pbl_test_assert_eq(s_polls[0][1], POLL_REMOTE_SERVICE_MAIL);
  pbl_test_assert_eq(s_polls[1][1], POLL_REMOTE_SERVICE_DATA_SPOOLING);
  pbl_test_assert_eq(s_polls[2][1], POLL_REMOTE_SERVICE_MAIL);
}

PBL_TEST(poll_remote, disabling_one_service_keeps_the_other) {
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_MAIL, 1, 2);
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_DATA_SPOOLING, 0, 0);
  prv_minutes(2);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  pbl_test_assert_eq(s_polls[0][1], POLL_REMOTE_SERVICE_MAIL);

  poll_remote_set_intervals(POLL_REMOTE_SERVICE_MAIL, 0, 0);
  prv_minutes(10);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
}

PBL_TEST(poll_remote, send_request_honours_min_interval) {
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_MAIL, 2, 10);
  poll_remote_send_request(POLL_REMOTE_SERVICE_MAIL);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
  prv_minutes(2);
  poll_remote_send_request(POLL_REMOTE_SERVICE_MAIL);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  // The count restarts
  poll_remote_send_request(POLL_REMOTE_SERVICE_MAIL);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
}

PBL_TEST(poll_remote, no_session) {
  s_session = nullptr;
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_MAIL, 1, 1);
  prv_minutes(3);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);

  s_session = SESSION;
  prv_minutes(1);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
}

PBL_TEST(poll_remote, start_stop_idempotent) {
  poll_remote_set_intervals(POLL_REMOTE_SERVICE_MAIL, 1, 2);
  prv_minutes(1);
  // Starting again doesn't restart the count
  poll_remote_start();
  prv_minutes(1);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);

  poll_remote_stop();
  poll_remote_stop();
  prv_minutes(4);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);

  // A restart counts from zero
  poll_remote_start();
  prv_minutes(1);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  prv_minutes(1);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 2);
}

PBL_TEST(poll_remote, set_interval_message) {
  const uint8_t msg[] = {0x02, POLL_REMOTE_SERVICE_DATA_SPOOLING, 2};
  prv_receive(msg, sizeof(msg));
  prv_minutes(2);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  pbl_test_assert_eq(s_polls[0][1], POLL_REMOTE_SERVICE_DATA_SPOOLING);

  // Zero turns it off
  const uint8_t off[] = {0x02, POLL_REMOTE_SERVICE_DATA_SPOOLING, 0};
  prv_receive(off, sizeof(off));
  prv_minutes(4);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
}

PBL_TEST(poll_remote, legacy_set_interval_message) {
  const uint8_t msg[] = {0x01, 3};
  prv_receive(msg, sizeof(msg));
  prv_minutes(3);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  pbl_test_assert_eq(s_polls[0][1], POLL_REMOTE_SERVICE_MAIL);
}

PBL_TEST(poll_remote, request_poll_message) {
  const uint8_t msg[] = {0x03, POLL_REMOTE_SERVICE_DATA_SPOOLING};
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  pbl_test_assert_eq(s_polls[0][0], 0x00);
  pbl_test_assert_eq(s_polls[0][1], POLL_REMOTE_SERVICE_DATA_SPOOLING);
}

PBL_TEST(poll_remote, malformed_messages) {
  const uint8_t bad_service_poll[] = {0x03, NUM_POLL_REMOTE_SERVICES};
  const uint8_t bad_service_interval[] = {0x02, NUM_POLL_REMOTE_SERVICES, 1};
  const uint8_t unknown[] = {0x00, 0};
  const uint8_t interval[] = {0x02, POLL_REMOTE_SERVICE_MAIL, 1};
  const uint8_t legacy[] = {0x01, 1};
  const uint8_t poll[] = {0x03, POLL_REMOTE_SERVICE_MAIL};
  prv_receive(bad_service_poll, sizeof(bad_service_poll));
  prv_receive(bad_service_interval, sizeof(bad_service_interval));
  prv_receive(unknown, sizeof(unknown));
  // Truncated
  prv_receive(interval, sizeof(interval) - 1);
  prv_receive(legacy, sizeof(legacy) - 1);
  prv_receive(poll, sizeof(poll) - 1);
  prv_receive(nullptr, 0);

  prv_minutes(5);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
}
