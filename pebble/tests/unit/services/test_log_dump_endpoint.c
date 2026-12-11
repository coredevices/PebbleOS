/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/logging/backend.h>
#include <pbl/logging/backend_flash.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <kernel/events.h>
#include <pbl_test.h>

extern void dump_log_protocol_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                           size_t length);

#define SESSION ((struct pbl_pp_session *)0x1234)
#define SB      ((struct pbl_pp_send_buffer *)0x5678)

FAKE_VALUE_FUNC(bool, pbl_log_flash_dump, int, pbl_log_flash_dump_line_cb_t,
                pbl_log_flash_dump_done_cb_t);
FAKE_VALUE_FUNC(struct pbl_pp_send_buffer *, pbl_pp_send_buffer_begin_bulk, struct pbl_pp_session *,
                uint16_t, size_t, uint32_t);
FAKE_VOID_FUNC(pbl_pp_send_buffer_end, struct pbl_pp_send_buffer *);
FAKE_VALUE_FUNC(int, pbl_pp_send, struct pbl_pp_session *, uint16_t, const uint8_t *, size_t,
                uint32_t);
FAKE_VALUE_FUNC(bool, pbl_pp_session_has_capability, const struct pbl_pp_session *,
                enum pbl_pp_capability);
FAKE_VOID_FUNC(pbl_pp_session_set_responsiveness, struct pbl_pp_session *,
               struct pbl_bt_responsiveness_req *, enum pbl_bt_response_time_state, uint16_t);

static const struct pbl_log_backend_api s_flash_api;
PBL_LOG_BACKEND_DEFINE(flash, s_flash_api, 0, true);

static bool s_flash_enabled_during_dump;
static PebbleEvent s_events[4];
static int s_num_events;
static uint8_t s_lines[256];
static size_t s_lines_len;
static uint8_t s_done[5];
static pbl_log_flash_dump_done_cb_t s_pending_done;

void pbl_log_backend_enable(const struct pbl_log_backend *backend) {
  backend->state->enabled = true;
}

void pbl_log_backend_disable(const struct pbl_log_backend *backend) {
  backend->state->enabled = false;
}

void event_put(PebbleEvent *event) {
  pbl_test_assert_lt(s_num_events, (int)PBL_ARRAY_SIZE(s_events));
  s_events[s_num_events++] = *event;
}

bool pbl_pp_send_buffer_write(struct pbl_pp_send_buffer *sb, const uint8_t *data, size_t length) {
  pbl_test_assert_ptr_eq(sb, SB);
  pbl_test_assert_le(s_lines_len + length, sizeof(s_lines));
  memcpy(&s_lines[s_lines_len], data, length);
  s_lines_len += length;
  return true;
}

static int prv_send(struct pbl_pp_session *session, uint16_t endpoint, const uint8_t *data,
                    size_t length, uint32_t timeout_ms) {
  pbl_test_assert_ptr_eq(session, SESSION);
  pbl_test_assert_eq(endpoint, PBL_PP_ENDPOINT_LOG_DUMP);
  pbl_test_assert_eq(length, sizeof(s_done));
  memcpy(s_done, data, length);
  return 0;
}

static bool prv_dump_two_lines(int generation, pbl_log_flash_dump_line_cb_t line_cb,
                               pbl_log_flash_dump_done_cb_t done_cb) {
  s_flash_enabled_during_dump = pbl_log_backend_is_enabled(PBL_LOG_BACKEND_GET(flash));
  uint8_t a[] = {'a', 'b'};
  uint8_t b[] = {'c'};
  pbl_test_assert(line_cb(a, sizeof(a)));
  pbl_test_assert(line_cb(b, sizeof(b)));
  done_cb(true);
  return true;
}

static bool prv_dump_missing(int generation, pbl_log_flash_dump_line_cb_t line_cb,
                             pbl_log_flash_dump_done_cb_t done_cb) {
  done_cb(false);
  return false;
}

static bool prv_dump_async(int generation, pbl_log_flash_dump_line_cb_t line_cb,
                           pbl_log_flash_dump_done_cb_t done_cb) {
  s_pending_done = done_cb;
  return true;
}

bool pbl_log_backend_is_enabled(const struct pbl_log_backend *backend) {
  return backend->state->enabled;
}

static void prv_receive(const uint8_t *data, size_t length) {
  dump_log_protocol_msg_callback(SESSION, data, length);
}

PBL_TEST_SETUP(log_dump_endpoint) {
  RESET_FAKE(pbl_log_flash_dump);
  RESET_FAKE(pbl_pp_send_buffer_begin_bulk);
  RESET_FAKE(pbl_pp_send_buffer_end);
  RESET_FAKE(pbl_pp_send);
  RESET_FAKE(pbl_pp_session_has_capability);
  RESET_FAKE(pbl_pp_session_set_responsiveness);
  pbl_pp_send_buffer_begin_bulk_fake.return_val = SB;
  pbl_pp_send_fake.custom_fake = prv_send;
  pbl_log_flash_dump_fake.custom_fake = prv_dump_two_lines;
  s_num_events = 0;
  s_lines_len = 0;
  memset(s_done, 0, sizeof(s_done));
  s_pending_done = nullptr;
  pbl_log_backend_enable(PBL_LOG_BACKEND_GET(flash));
}

PBL_TEST(log_dump_endpoint, dump_generation) {
  const uint8_t msg[] = {0x10, 3, 0x44, 0x33, 0x22, 0x11};
  prv_receive(msg, sizeof(msg));

  pbl_test_assert_eq(pbl_log_flash_dump_fake.call_count, 1);
  pbl_test_assert_eq(pbl_log_flash_dump_fake.arg0_val, 3);
  // Logging to flash is paused for the dump only
  pbl_test_assert(!s_flash_enabled_during_dump);
  pbl_test_assert(pbl_log_backend_is_enabled(PBL_LOG_BACKEND_GET(flash)));

  // One message per line, with the cookie
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_bulk_fake.call_count, 2);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_bulk_fake.arg1_history[0], PBL_PP_ENDPOINT_LOG_DUMP);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_bulk_fake.arg2_history[0], 2 + 5);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_bulk_fake.arg2_history[1], 1 + 5);
  pbl_test_assert_eq(pbl_pp_send_buffer_end_fake.call_count, 2);
  const uint8_t lines[] = {0x80, 0x44, 0x33, 0x22, 0x11, 'a', 'b',
                           0x80, 0x44, 0x33, 0x22, 0x11, 'c'};
  pbl_test_assert_eq(s_lines_len, sizeof(lines));
  pbl_test_assert_mem_eq(s_lines, lines, sizeof(lines));

  // Then done
  const uint8_t done[] = {0x81, 0x44, 0x33, 0x22, 0x11};
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 1);
  pbl_test_assert_mem_eq(s_done, done, sizeof(done));

  // Fast while dumping, slow once done
  pbl_test_assert_eq(pbl_pp_session_set_responsiveness_fake.arg2_history[0],
                     PBL_BT_RESPONSE_TIME_MIN);
  pbl_test_assert_eq(pbl_pp_session_set_responsiveness_fake.arg2_val, PBL_BT_RESPONSE_TIME_MAX);

  pbl_test_assert_eq(s_num_events, 2);
  pbl_test_assert_eq(s_events[0].type, PEBBLE_GATHER_DEBUG_INFO_EVENT);
  pbl_test_assert_eq(s_events[0].debug_info.source, DebugInfoSourceFWLogs);
  pbl_test_assert_eq(s_events[0].debug_info.state, DebugInfoStateStarted);
  pbl_test_assert_eq(s_events[1].debug_info.state, DebugInfoStateFinished);
}

PBL_TEST(log_dump_endpoint, dump_current_and_previous) {
  const uint8_t current[] = {0x00, 1, 0, 0, 0};
  prv_receive(current, sizeof(current));
  pbl_test_assert_eq(pbl_log_flash_dump_fake.arg0_val, 0);

  const uint8_t previous[] = {0x01, 2, 0, 0, 0};
  prv_receive(previous, sizeof(previous));
  pbl_test_assert_eq(pbl_log_flash_dump_fake.call_count, 2);
  pbl_test_assert_eq(pbl_log_flash_dump_fake.arg0_val, 1);
  pbl_test_assert_eq(s_done[1], 2);
}

PBL_TEST(log_dump_endpoint, missing_generation) {
  pbl_log_flash_dump_fake.custom_fake = prv_dump_missing;
  const uint8_t msg[] = {0x10, 7, 1, 0, 0, 0};

  // Remotes that dump on and on are told there are no logs
  pbl_pp_session_has_capability_fake.return_val = true;
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(pbl_pp_session_has_capability_fake.arg1_val, PBL_PP_CAP_INFINITE_LOG_DUMPING);
  pbl_test_assert_eq(s_done[0], 0x82);

  // Others just that it is done
  pbl_pp_session_has_capability_fake.return_val = false;
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(s_done[0], 0x81);
  pbl_test_assert_eq(pbl_pp_send_buffer_begin_bulk_fake.call_count, 0);
}

PBL_TEST(log_dump_endpoint, no_send_buffer) {
  pbl_pp_send_buffer_begin_bulk_fake.return_val = nullptr;
  pbl_log_flash_dump_fake.custom_fake = prv_dump_async;
  const uint8_t msg[] = {0x00, 1, 0, 0, 0};
  prv_receive(msg, sizeof(msg));

  uint8_t line[] = {'x'};
  pbl_log_flash_dump_line_cb_t line_cb = pbl_log_flash_dump_fake.arg1_val;
  pbl_test_assert(!line_cb(line, sizeof(line)));
  pbl_test_assert_eq(s_lines_len, 0);
  s_pending_done(true);
}

PBL_TEST(log_dump_endpoint, already_dumping) {
  pbl_log_flash_dump_fake.custom_fake = prv_dump_async;
  const uint8_t msg[] = {0x00, 1, 0, 0, 0};
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(pbl_log_flash_dump_fake.call_count, 1);

  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(pbl_log_flash_dump_fake.call_count, 1);
  pbl_test_assert_eq(s_num_events, 1);

  // Once done, a new dump may start
  s_pending_done(true);
  prv_receive(msg, sizeof(msg));
  pbl_test_assert_eq(pbl_log_flash_dump_fake.call_count, 2);
  s_pending_done(true);
}

PBL_TEST(log_dump_endpoint, ignored_commands) {
  const uint8_t a[] = {0x02, 1, 0, 0, 0};
  const uint8_t b[] = {0x03, 1, 0, 0, 0};
  const uint8_t c[] = {0x11, 1, 1, 0, 0, 0};
  const uint8_t d[] = {0x55, 1, 0, 0, 0};
  prv_receive(a, sizeof(a));
  prv_receive(b, sizeof(b));
  prv_receive(c, sizeof(c));
  prv_receive(d, sizeof(d));
  pbl_test_assert_eq(pbl_log_flash_dump_fake.call_count, 0);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
}

PBL_TEST(log_dump_endpoint, malformed) {
  const uint8_t gen[] = {0x10, 1, 0, 0, 0, 0, 0};
  const uint8_t dump[] = {0x00, 1, 0, 0, 0, 0};
  prv_receive(gen, sizeof(gen) - 2);
  prv_receive(gen, sizeof(gen));
  prv_receive(dump, sizeof(dump) - 2);
  prv_receive(dump, sizeof(dump));
  prv_receive(nullptr, 0);
  pbl_test_assert_eq(pbl_log_flash_dump_fake.call_count, 0);
  pbl_test_assert_eq(pbl_pp_send_fake.call_count, 0);
}
