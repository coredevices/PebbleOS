/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/console/console.h>
#include <pbl/kernel/work.h>
#include <pbl/pp/transport.h>
#include <pbl/pp/transports/console.h>

#include <fff.h>
#include <pbl_test.h>

#define SESSION ((struct pbl_pp_session *)0x1234)

#define OPCODE_DATA  1U
#define OPCODE_OPEN  2U
#define OPCODE_CLOSE 3U

#define MSS (PBL_CONSOLE_FRAME_MTU - 1U)

FAKE_VALUE_FUNC(struct pbl_pp_session *, pbl_pp_session_open, const struct pbl_pp_transport *,
                enum pbl_pp_destination);
FAKE_VOID_FUNC(pbl_pp_session_close, struct pbl_pp_session *);
FAKE_VOID_FUNC(pbl_pp_session_set_capabilities, struct pbl_pp_session *, uint32_t);
FAKE_VOID_FUNC(pbl_pp_session_receive, struct pbl_pp_session *, const uint8_t *, size_t);
FAKE_VOID_FUNC(pbl_pp_session_send_next, struct pbl_pp_session *);
FAKE_VALUE_FUNC(size_t, pbl_pp_session_send_queue_length, const struct pbl_pp_session *);
FAKE_VALUE_FUNC(size_t, pbl_pp_session_send_queue_copy, struct pbl_pp_session *, size_t, size_t,
                uint8_t *);
FAKE_VOID_FUNC(pbl_pp_session_send_queue_consume, struct pbl_pp_session *, size_t);
FAKE_VOID_FUNC(pbl_console_frame_send, char, uint8_t, const void *, size_t);
FAKE_VALUE_FUNC(bool, pbl_delayed_work_reschedule, struct pbl_workq *, struct pbl_delayed_work *,
                pbl_timeout_t);
FAKE_VALUE_FUNC(bool, pbl_delayed_work_cancel, struct pbl_delayed_work *);

#define FAKES(FAKE)                       \
  FAKE(pbl_pp_session_open)               \
  FAKE(pbl_pp_session_close)              \
  FAKE(pbl_pp_session_set_capabilities)   \
  FAKE(pbl_pp_session_receive)            \
  FAKE(pbl_pp_session_send_next)          \
  FAKE(pbl_pp_session_send_queue_length)  \
  FAKE(pbl_pp_session_send_queue_copy)    \
  FAKE(pbl_pp_session_send_queue_consume) \
  FAKE(pbl_console_frame_send)            \
  FAKE(pbl_delayed_work_reschedule)       \
  FAKE(pbl_delayed_work_cancel)

static uint8_t s_txq[2048];
static size_t s_txq_len;

// The last frame sent
static uint8_t s_frame[PBL_CONSOLE_FRAME_MTU];
static size_t s_frame_len;

static size_t prv_length(const struct pbl_pp_session *session) {
  return s_txq_len;
}

static size_t prv_copy(struct pbl_pp_session *session, size_t offset, size_t length, uint8_t *out) {
  size_t n = s_txq_len - offset < length ? s_txq_len - offset : length;

  memcpy(out, &s_txq[offset], n);
  return n;
}

static void prv_consume(struct pbl_pp_session *session, size_t length) {
  memmove(s_txq, &s_txq[length], s_txq_len - length);
  s_txq_len -= length;
}

static void prv_session_send_next(struct pbl_pp_session *session) {
  pbl_pp_console_transport.send_next(session);
}

static void prv_frame_send(char channel, uint8_t seq, const void *data, size_t len) {
  pbl_test_assert_eq(channel, PBL_CONSOLE_CHANNEL_PP);
  pbl_test_assert(len <= sizeof(s_frame));
  memcpy(s_frame, data, len);
  s_frame_len = len;
}

static void prv_enqueue(size_t len) {
  for (size_t i = 0U; i < len; i++) {
    s_txq[s_txq_len + i] = (uint8_t)(s_txq_len + i);
  }
  s_txq_len += len;
}

static void prv_rx(const void *data, size_t len) {
  pbl_pp_console_receive(data, len);
}

static void prv_rx_opcode(uint8_t opcode) {
  prv_rx(&opcode, 1U);
}

// The last frame was the single opcode
static void prv_assert_opcode(uint8_t opcode) {
  pbl_test_assert_eq(s_frame_len, 1);
  pbl_test_assert_eq(s_frame[0], opcode);
  pbl_test_assert_eq(pbl_console_frame_send_fake.arg1_val, 0);
}

// The last frame was data of len bytes, with seq, from the head of what was queued at off
static void prv_assert_data(uint8_t seq, size_t len, size_t off) {
  pbl_test_assert_eq(pbl_console_frame_send_fake.arg1_val, seq);
  pbl_test_assert_eq(s_frame_len, 1U + len);
  pbl_test_assert_eq(s_frame[0], OPCODE_DATA);
  for (size_t i = 0U; i < len; i++) {
    pbl_test_assert_eq(s_frame[1U + i], (uint8_t)(off + i));
  }
}

static void prv_timer_fires(void) {
  struct pbl_delayed_work *dwork = pbl_delayed_work_reschedule_fake.arg1_val;

  pbl_test_assert(dwork != nullptr);
  dwork->work.fn(&dwork->work);
}

static void prv_open(void) {
  prv_rx_opcode(OPCODE_OPEN);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 1);
}

PBL_TEST_SETUP(pp_console) {
  // Close what the last test left open
  prv_rx_opcode(OPCODE_CLOSE);

  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  pbl_pp_session_open_fake.return_val = SESSION;
  pbl_pp_session_send_queue_length_fake.custom_fake = prv_length;
  pbl_pp_session_send_queue_copy_fake.custom_fake = prv_copy;
  pbl_pp_session_send_queue_consume_fake.custom_fake = prv_consume;
  pbl_pp_session_send_next_fake.custom_fake = prv_session_send_next;
  pbl_console_frame_send_fake.custom_fake = prv_frame_send;
  s_txq_len = 0U;
  s_frame_len = 0U;
}

PBL_TEST(pp_console, open_close) {
  prv_open();
  pbl_test_assert_ptr_eq(pbl_pp_session_open_fake.arg0_val, &pbl_pp_console_transport);
  pbl_test_assert_eq(pbl_pp_session_open_fake.arg1_val, PBL_PP_DESTINATION_HYBRID);
  pbl_test_assert_eq(pbl_pp_session_set_capabilities_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_pp_session_set_capabilities_fake.arg0_val, SESSION);
  prv_assert_opcode(OPCODE_OPEN);

  // Opening again keeps the session, and answers
  s_frame_len = 0U;
  prv_rx_opcode(OPCODE_OPEN);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 1);
  prv_assert_opcode(OPCODE_OPEN);

  prv_rx_opcode(OPCODE_CLOSE);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_pp_session_close_fake.arg0_val, SESSION);
  prv_assert_opcode(OPCODE_CLOSE);

  // Closing again only answers
  s_frame_len = 0U;
  prv_rx_opcode(OPCODE_CLOSE);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 1);
  prv_assert_opcode(OPCODE_CLOSE);
}

PBL_TEST(pp_console, open_fails) {
  pbl_pp_session_open_fake.return_val = nullptr;
  prv_rx_opcode(OPCODE_OPEN);
  pbl_test_assert_eq(pbl_pp_session_set_capabilities_fake.call_count, 0);
  prv_assert_opcode(OPCODE_OPEN);
}

PBL_TEST(pp_console, receive) {
  const uint8_t data[] = {OPCODE_DATA, 'h', 'i'};

  prv_open();
  prv_rx(data, sizeof(data));
  pbl_test_assert_eq(pbl_pp_session_receive_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_pp_session_receive_fake.arg0_val, SESSION);
  pbl_test_assert_eq(pbl_pp_session_receive_fake.arg2_val, 2);
}

PBL_TEST(pp_console, receive_without_session) {
  const uint8_t data[] = {OPCODE_DATA, 'h', 'i'};

  // The host is told the session is gone
  prv_rx(data, sizeof(data));
  pbl_test_assert_eq(pbl_pp_session_receive_fake.call_count, 0);
  prv_assert_opcode(OPCODE_CLOSE);
}

PBL_TEST(pp_console, ignored_frames) {
  const uint8_t unknown = 0x42U;

  prv_rx(&unknown, 0U);
  prv_rx(&unknown, 1U);
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 0);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 0);
}

PBL_TEST(pp_console, send_ack) {
  prv_open();
  prv_enqueue(10U);

  pbl_pp_console_transport.send_next(SESSION);
  prv_assert_data(1U, 10U, 0U);
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.call_count, 1);
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.arg2_val.ticks, PBL_MSEC(200U).ticks);

  // One frame in flight
  prv_enqueue(5U);
  pbl_pp_console_transport.send_next(SESSION);
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 2);

  // Not its acknowledgement
  pbl_pp_console_ack(2U);
  pbl_test_assert_eq(s_txq_len, 15);

  // The acknowledgement frees the bytes, and the next frame goes
  pbl_pp_console_ack(1U);
  pbl_test_assert_eq(pbl_delayed_work_cancel_fake.call_count, 1);
  pbl_test_assert_eq(pbl_pp_session_send_next_fake.call_count, 1);
  prv_assert_data(2U, 5U, 10U);

  pbl_pp_console_ack(2U);
  pbl_test_assert_eq(s_txq_len, 0);
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 3);

  // Nothing in flight
  pbl_pp_console_ack(2U);
  pbl_test_assert_eq(pbl_pp_session_send_next_fake.call_count, 2);
}

PBL_TEST(pp_console, send_split) {
  prv_open();
  prv_enqueue(MSS + 10U);

  pbl_pp_console_transport.send_next(SESSION);
  prv_assert_data(1U, MSS, 0U);
  pbl_pp_console_ack(1U);
  prv_assert_data(2U, 10U, MSS);
}

PBL_TEST(pp_console, send_ignored) {
  prv_enqueue(10U);
  pbl_pp_console_transport.send_next(SESSION);
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 0);

  prv_open();
  pbl_pp_console_transport.send_next((struct pbl_pp_session *)0x5678);
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 1);

  s_txq_len = 0U;
  pbl_pp_console_transport.send_next(SESSION);
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 1);
}

PBL_TEST(pp_console, sequence_wraps) {
  prv_open();

  // Sequence numbers run from 1 to 255, 0 being for frames that need no acknowledgement
  for (unsigned int i = 1U; i <= 256U; i++) {
    prv_enqueue(1U);
    pbl_pp_console_transport.send_next(SESSION);
    pbl_test_assert_eq(pbl_console_frame_send_fake.arg1_val, i == 256U ? 1U : i);
    pbl_pp_console_ack(pbl_console_frame_send_fake.arg1_val);
  }

  // A new session starts over
  prv_rx_opcode(OPCODE_CLOSE);
  prv_rx_opcode(OPCODE_OPEN);
  prv_enqueue(1U);
  pbl_pp_console_transport.send_next(SESSION);
  pbl_test_assert_eq(pbl_console_frame_send_fake.arg1_val, 1);
}

PBL_TEST(pp_console, retry) {
  prv_open();
  prv_enqueue(10U);
  pbl_pp_console_transport.send_next(SESSION);

  // The frame goes again until the host acknowledges it
  prv_timer_fires();
  prv_assert_data(1U, 10U, 0U);
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 3);
  pbl_test_assert_eq(pbl_delayed_work_reschedule_fake.call_count, 2);

  pbl_pp_console_ack(1U);
  pbl_test_assert_eq(s_txq_len, 0);

  // Late: nothing to send again
  prv_timer_fires();
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 3);
}

PBL_TEST(pp_console, retry_gives_up) {
  prv_open();
  prv_enqueue(10U);
  pbl_pp_console_transport.send_next(SESSION);

  for (unsigned int i = 0U; i < 24U; i++) {
    prv_timer_fires();
  }
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 1 + 1 + 24);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 0);

  // The 25th time, the session closes
  prv_timer_fires();
  pbl_test_assert_eq(pbl_console_frame_send_fake.call_count, 26);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 1);

  // The bytes stay queued for the next session
  pbl_test_assert_eq(s_txq_len, 10);
  pbl_pp_console_ack(1U);
  pbl_test_assert_eq(s_txq_len, 10);
}
