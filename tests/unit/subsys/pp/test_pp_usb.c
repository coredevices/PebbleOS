/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_udc.h"

#include <pbl/pp/transport.h>
#include <pbl/pp/transports/usb.h>

#include <fff.h>

#define SESSION ((struct pbl_pp_session *)0x1234)

#define REQ_OPEN  0x01U
#define REQ_CLOSE 0x02U

#define VENDOR (PBL_USB_TYPE_VENDOR | PBL_USB_RECIP_INTERFACE)

#define MPS 64U

FAKE_VALUE_FUNC(struct pbl_pp_session *, pbl_pp_session_open, const struct pbl_pp_transport *,
                enum pbl_pp_destination);
FAKE_VOID_FUNC(pbl_pp_session_close, struct pbl_pp_session *);
FAKE_VOID_FUNC(pbl_pp_session_set_capabilities, struct pbl_pp_session *, uint32_t);
FAKE_VOID_FUNC(pbl_pp_session_receive, struct pbl_pp_session *, const uint8_t *, size_t);
FAKE_VOID_FUNC(pbl_pp_session_send_next, struct pbl_pp_session *);
FAKE_VALUE_FUNC(size_t, pbl_pp_session_send_queue_copy, struct pbl_pp_session *, size_t, size_t,
                uint8_t *);
FAKE_VOID_FUNC(pbl_pp_session_send_queue_consume, struct pbl_pp_session *, size_t);

#define FAKES(FAKE)                     \
  FAKE(pbl_pp_session_open)             \
  FAKE(pbl_pp_session_close)            \
  FAKE(pbl_pp_session_set_capabilities) \
  FAKE(pbl_pp_session_receive)          \
  FAKE(pbl_pp_session_send_next)        \
  FAKE(pbl_pp_session_send_queue_copy)  \
  FAKE(pbl_pp_session_send_queue_consume)

static uint8_t s_ep_out;
static uint8_t s_ep_in;

// The session's send queue
static uint8_t s_txq[2048];
static size_t s_txq_len;

// What the session received
static uint8_t s_rx[1024];
static size_t s_rx_len;

#define QUEUED(ep)     s_queued[((ep) & 0x80U) != 0U][(ep) & 0x0fU]
#define QUEUED_BUF(ep) s_queued_buf[((ep) & 0x80U) != 0U][(ep) & 0x0fU]

static size_t prv_copy(struct pbl_pp_session *session, size_t offset, size_t length, uint8_t *out) {
  size_t n = s_txq_len - offset < length ? s_txq_len - offset : length;

  memcpy(out, &s_txq[offset], n);
  return n;
}

static void prv_consume(struct pbl_pp_session *session, size_t length) {
  memmove(s_txq, &s_txq[length], s_txq_len - length);
  s_txq_len -= length;
}

static void prv_receive(struct pbl_pp_session *session, const uint8_t *data, size_t length) {
  memcpy(&s_rx[s_rx_len], data, length);
  s_rx_len += length;
}

// The session sends what it has queued, as it does when asked
static void prv_session_send_next(struct pbl_pp_session *session) {
  pbl_pp_usb_transport.send_next(session);
}

static void prv_enqueue(size_t len) {
  for (size_t i = 0U; i < len; i++) {
    s_txq[s_txq_len + i] = (uint8_t)(s_txq_len + i);
  }
  s_txq_len += len;
}

static int prv_vendor_out(uint8_t req, uint16_t length) {
  return prv_request(VENDOR, req, 0U, 0U, length);
}

static void prv_configure(uint16_t config) {
  pbl_test_assert_eq(
      prv_request(PBL_USB_TYPE_STANDARD, PBL_USB_REQ_SET_CONFIGURATION, config, 0U, 0U), 0);
}

static void prv_open(void) {
  pbl_test_assert_eq(prv_vendor_out(REQ_OPEN, 0U), 0);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 1);
  RESET_FAKE(pbl_pp_session_open);
  pbl_pp_session_open_fake.return_val = SESSION;
}

PBL_TEST_SETUP(pp_usb) {
  pbl_test_assert_eq(pbl_usbd_enable(), 0);
  prv_configure(0U);

  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  pbl_pp_session_open_fake.return_val = SESSION;
  pbl_pp_session_send_queue_copy_fake.custom_fake = prv_copy;
  pbl_pp_session_send_queue_consume_fake.custom_fake = prv_consume;
  pbl_pp_session_receive_fake.custom_fake = prv_receive;
  pbl_pp_session_send_next_fake.custom_fake = prv_session_send_next;
  s_txq_len = 0U;
  s_rx_len = 0U;
  s_fail_ep = 0U;

  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_CONFIGURATION, 0U), 9 + 9 + 2 * 7);
  s_ep_out = s_in[18 + 2];
  s_ep_in = s_in[25 + 2];

  memset(s_queued, 0xff, sizeof(s_queued));
  prv_configure(1U);
}

PBL_TEST(pp_usb, descriptor) {
  int len;

  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_CONFIGURATION, 0U), 9 + 9 + 2 * 7);
  pbl_test_assert_eq(s_in[9 + 5], PBL_PP_USB_CLASS);
  pbl_test_assert_eq(s_in[9 + 6], PBL_PP_USB_SUBCLASS);
  pbl_test_assert_eq(s_in[9 + 7], PBL_PP_USB_PROTOCOL);
  pbl_test_assert_eq(s_ep_out & 0x80U, 0);
  pbl_test_assert_eq(s_ep_in & 0x80U, 0x80);

  len = prv_get_descriptor(PBL_USB_DESC_STRING, s_in[9 + 8]);
  prv_assert_utf16(2U, (size_t)len - 2U, "Pebble protocol");
}

PBL_TEST(pp_usb, open_close) {
  // Configuring starts the reception, not a session
  pbl_test_assert_eq(QUEUED(s_ep_out), 1024);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 0);

  pbl_test_assert_eq(prv_vendor_out(REQ_OPEN, 0U), 0);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_pp_session_open_fake.arg0_val, &pbl_pp_usb_transport);
  pbl_test_assert_eq(pbl_pp_session_open_fake.arg1_val, PBL_PP_DESTINATION_HYBRID);
  pbl_test_assert_eq(pbl_pp_session_set_capabilities_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_pp_session_set_capabilities_fake.arg0_val, SESSION);
  pbl_test_assert(pbl_pp_session_set_capabilities_fake.arg1_val != 0U);

  // Opening again starts a new session
  pbl_test_assert_eq(prv_vendor_out(REQ_OPEN, 0U), 0);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 1);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 2);

  pbl_test_assert_eq(prv_vendor_out(REQ_CLOSE, 0U), 0);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 2);
  pbl_test_assert_ptr_eq(pbl_pp_session_close_fake.arg0_val, SESSION);

  // Nothing to close
  pbl_test_assert_eq(prv_vendor_out(REQ_CLOSE, 0U), 0);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 2);
}

PBL_TEST(pp_usb, open_fails) {
  pbl_pp_session_open_fake.return_val = nullptr;
  pbl_test_assert_eq(prv_vendor_out(REQ_OPEN, 0U), 0);
  pbl_test_assert_eq(pbl_pp_session_set_capabilities_fake.call_count, 0);

  pbl_test_assert_eq(prv_vendor_out(REQ_CLOSE, 0U), 0);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 0);
}

PBL_TEST(pp_usb, unconfigured_closes) {
  prv_open();
  prv_configure(0U);
  pbl_test_assert_eq(pbl_pp_session_close_fake.call_count, 1);

  // The host must open it again
  prv_configure(1U);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 0);
}

PBL_TEST(pp_usb, invalid_requests) {
  pbl_test_assert_eq(prv_request(VENDOR, REQ_OPEN, 0U, 0U, 1U), -1);
  pbl_test_assert_eq(prv_vendor_out(0x03U, 0U), -1);
  pbl_test_assert_eq(
      prv_request(PBL_USB_TYPE_CLASS | PBL_USB_RECIP_INTERFACE, REQ_OPEN, 0U, 0U, 0U), -1);
  pbl_test_assert_eq(pbl_pp_session_open_fake.call_count, 0);
}

PBL_TEST(pp_usb, receive) {
  uint8_t *buf = QUEUED_BUF(s_ep_out);

  // No session: dropped, the reception goes on
  memcpy(buf, "abc", 3U);
  QUEUED(s_ep_out) = -1;
  s_cb->xfer_done(UDC, s_ep_out, 3, nullptr);
  pbl_test_assert_eq(pbl_pp_session_receive_fake.call_count, 0);
  pbl_test_assert_eq(QUEUED(s_ep_out), 1024);

  prv_open();
  memcpy(buf, "hello", 5U);
  s_cb->xfer_done(UDC, s_ep_out, 5, nullptr);
  pbl_test_assert_eq(pbl_pp_session_receive_fake.call_count, 1);
  pbl_test_assert_ptr_eq(pbl_pp_session_receive_fake.arg0_val, SESSION);
  pbl_test_assert_eq(s_rx_len, 5);
  pbl_test_assert_mem_eq(s_rx, "hello", 5U);

  // Nothing received
  s_cb->xfer_done(UDC, s_ep_out, 0, nullptr);
  pbl_test_assert_eq(pbl_pp_session_receive_fake.call_count, 1);

  // An aborted transfer is not received again
  QUEUED(s_ep_out) = -1;
  s_cb->xfer_done(UDC, s_ep_out, -ECONNABORTED, nullptr);
  pbl_test_assert_eq(pbl_pp_session_receive_fake.call_count, 1);
  pbl_test_assert_eq(QUEUED(s_ep_out), -1);
}

PBL_TEST(pp_usb, send) {
  prv_open();
  prv_enqueue(100U);

  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), 100);
  pbl_test_assert_eq(s_txq_len, 0);
  for (size_t i = 0U; i < 100U; i++) {
    pbl_test_assert_eq(((uint8_t *)QUEUED_BUF(s_ep_in))[i], (uint8_t)i);
  }

  // One transfer at a time
  prv_enqueue(10U);
  QUEUED(s_ep_in) = -1;
  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), -1);

  // Once it is done, the session sends the rest
  s_cb->xfer_done(UDC, s_ep_in, 100, nullptr);
  pbl_test_assert_eq(pbl_pp_session_send_next_fake.call_count, 1);
  pbl_test_assert_eq(QUEUED(s_ep_in), 10);
  pbl_test_assert_eq(s_txq_len, 0);

  // Nothing left
  QUEUED(s_ep_in) = -1;
  s_cb->xfer_done(UDC, s_ep_in, 10, nullptr);
  pbl_test_assert_eq(QUEUED(s_ep_in), -1);
}

PBL_TEST(pp_usb, send_large) {
  prv_open();
  prv_enqueue(1500U);

  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), 1024);
  pbl_test_assert_eq(s_txq_len, 476);

  // Full packets: a zero-length one ends the transfer before the next
  s_cb->xfer_done(UDC, s_ep_in, 1024, nullptr);
  pbl_test_assert_eq(QUEUED(s_ep_in), 0);
  pbl_test_assert_eq(pbl_pp_session_send_next_fake.call_count, 0);

  s_cb->xfer_done(UDC, s_ep_in, 0, nullptr);
  pbl_test_assert_eq(QUEUED(s_ep_in), 476);
  pbl_test_assert_eq(s_txq_len, 0);
}

PBL_TEST(pp_usb, send_ignored) {
  prv_enqueue(10U);

  // No session yet, or another one
  pbl_pp_usb_transport.send_next(SESSION);
  prv_open();
  pbl_pp_usb_transport.send_next((struct pbl_pp_session *)0x5678);
  pbl_test_assert_eq(QUEUED(s_ep_in), -1);
  pbl_test_assert_eq(s_txq_len, 10);

  // Nothing queued
  s_txq_len = 0U;
  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), -1);

  // Not configured
  prv_enqueue(10U);
  prv_configure(0U);
  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), -1);
}

PBL_TEST(pp_usb, send_fails) {
  prv_open();
  prv_enqueue(10U);

  // The bytes are lost, the next ones go
  s_fail_ep = s_ep_in;
  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), -1);
  pbl_test_assert_eq(s_txq_len, 0);

  s_fail_ep = 0U;
  prv_enqueue(20U);
  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), 20);
}

PBL_TEST(pp_usb, zlp_fails) {
  prv_open();
  prv_enqueue(MPS);
  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), MPS);

  // Without the zero-length packet, the next transfer goes anyway
  prv_enqueue(5U);
  s_fail_ep = s_ep_in;
  s_cb->xfer_done(UDC, s_ep_in, MPS, nullptr);
  pbl_test_assert_eq(pbl_pp_session_send_next_fake.call_count, 1);
  s_fail_ep = 0U;
}

PBL_TEST(pp_usb, send_aborted) {
  prv_open();
  prv_enqueue(10U);
  pbl_pp_usb_transport.send_next(SESSION);

  // Not sent: the session is not asked for more, the next send goes
  s_cb->xfer_done(UDC, s_ep_in, -ECONNABORTED, nullptr);
  pbl_test_assert_eq(pbl_pp_session_send_next_fake.call_count, 0);
  prv_enqueue(5U);
  pbl_pp_usb_transport.send_next(SESSION);
  pbl_test_assert_eq(QUEUED(s_ep_in), 5);
}
