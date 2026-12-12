/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_udc.h"

#include <pbl/util/byteorder.h>

// The addresses the stack gave the endpoints, in the order of the descriptors
enum {
  LOOP_OUT,
  LOOP_IN,
  SINK,
  SOURCE,
  INT,
  NUM_EPS
};

static uint8_t s_ep[NUM_EPS];

#define EP_LOOP_OUT s_ep[LOOP_OUT]
#define EP_LOOP_IN  s_ep[LOOP_IN]
#define EP_SINK     s_ep[SINK]
#define EP_SOURCE   s_ep[SOURCE]
#define EP_INT      s_ep[INT]

#define QUEUED(ep)      s_queued[((ep) & 0x80U) != 0U][(ep) & 0x0fU]
#define QUEUED_BUF(ep)  s_queued_buf[((ep) & 0x80U) != 0U][(ep) & 0x0fU]
#define QUEUED_DATA(ep) s_queued_data[((ep) & 0x80U) != 0U][(ep) & 0x0fU]

#define LOOP_LEN   4608
#define STREAM_LEN 512
#define MPS        64U

#define REQ_WRITE 0x01U
#define REQ_READ  0x02U
#define REQ_STALL 0x03U
#define REQ_RESET 0x04U
#define REQ_STATS 0x05U

#define VENDOR (PBL_USB_TYPE_VENDOR | PBL_USB_RECIP_INTERFACE)

enum {
  STAT_LOOP_BYTES,
  STAT_SOURCE_BYTES,
  STAT_SINK_BYTES,
  STAT_SINK_ERRORS,
  STAT_INT_PACKETS,
};

static uint32_t prv_stat(unsigned int stat) {
  pbl_test_assert_eq(prv_request_in(VENDOR, REQ_STATS, 0U, 0U, 20U), 20);
  return pbl_get_le32(&s_in[4U * stat]);
}

static void prv_configure(uint16_t config) {
  pbl_test_assert_eq(
      prv_request(PBL_USB_TYPE_STANDARD, PBL_USB_REQ_SET_CONFIGURATION, config, 0U, 0U), 0);
}

PBL_TEST_SETUP(usb_test) {
  pbl_test_assert_eq(pbl_usbd_enable(), 0);
  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_CONFIGURATION, 0U), 9 + 9 + 5 * 7);
  for (size_t i = 0U; i < NUM_EPS; i++) {
    s_ep[i] = s_in[18U + 7U * i + 2U];
  }
  memset(s_queued, 0xff, sizeof(s_queued));
  prv_configure(0U);
  prv_configure(1U);
  pbl_test_assert_eq(prv_request(VENDOR, REQ_RESET, 0U, 0U, 0U), 0);
}

PBL_TEST(usb_test, descriptor) {
  pbl_test_assert_eq(prv_get_descriptor(PBL_USB_DESC_CONFIGURATION, 0U), 9 + 9 + 5 * 7);
  pbl_test_assert_eq(s_in[9 + 4], 5);
  pbl_test_assert_eq(s_in[9 + 5], 0xff);
  pbl_test_assert_eq(EP_LOOP_OUT & 0x80U, 0);
  pbl_test_assert_eq(EP_LOOP_IN & 0x80U, 0x80);
  pbl_test_assert_eq(EP_SINK & 0x80U, 0);
  pbl_test_assert_eq(EP_SOURCE & 0x80U, 0x80);
  pbl_test_assert_eq(EP_INT & 0x80U, 0x80);
  pbl_test_assert_eq(s_in[18 + 3], PBL_UDC_EP_BULK);
  pbl_test_assert_eq(s_in[46 + 3], PBL_UDC_EP_INTERRUPT);
  pbl_test_assert_eq(prv_le16(46U + 4U), 16);
}

PBL_TEST(usb_test, configured) {
  pbl_test_assert_eq(QUEUED(EP_LOOP_OUT), LOOP_LEN);
  pbl_test_assert_eq(QUEUED(EP_SINK), STREAM_LEN);
  pbl_test_assert_eq(QUEUED(EP_SOURCE), STREAM_LEN);
  pbl_test_assert_eq(QUEUED(EP_INT), 16);
  pbl_test_assert_eq(QUEUED(EP_LOOP_IN), -1);
}

PBL_TEST(usb_test, loopback) {
  uint8_t *buf = QUEUED_BUF(EP_LOOP_OUT);

  for (int i = 0; i < 100; i++) {
    buf[i] = (uint8_t)(i ^ 0x5a);
  }
  s_cb->xfer_done(UDC, EP_LOOP_OUT, 100, nullptr);
  pbl_test_assert_eq(QUEUED(EP_LOOP_IN), 100);
  pbl_test_assert_mem_eq(QUEUED_BUF(EP_LOOP_IN), buf, 100U);

  QUEUED(EP_LOOP_OUT) = -1;
  s_cb->xfer_done(UDC, EP_LOOP_IN, 100, nullptr);
  pbl_test_assert_eq(QUEUED(EP_LOOP_OUT), LOOP_LEN);
  pbl_test_assert_eq(prv_stat(STAT_LOOP_BYTES), 100);
}

PBL_TEST(usb_test, loopback_full_packets) {
  s_cb->xfer_done(UDC, EP_LOOP_OUT, 2 * MPS, nullptr);
  pbl_test_assert_eq(QUEUED(EP_LOOP_IN), 2 * MPS);

  // A zero-length packet ends it before the next transfer is received
  QUEUED(EP_LOOP_OUT) = -1;
  s_cb->xfer_done(UDC, EP_LOOP_IN, 2 * MPS, nullptr);
  pbl_test_assert_eq(QUEUED(EP_LOOP_IN), 0);
  pbl_test_assert_eq(QUEUED(EP_LOOP_OUT), -1);

  s_cb->xfer_done(UDC, EP_LOOP_IN, 0, nullptr);
  pbl_test_assert_eq(QUEUED(EP_LOOP_OUT), LOOP_LEN);
}

PBL_TEST(usb_test, source) {
  const uint8_t *buf = QUEUED_BUF(EP_SOURCE);
  uint8_t seq = buf[0];

  // Each packet counts up from its sequence number
  for (unsigned int round = 0U; round < 2U; round++) {
    buf = QUEUED_BUF(EP_SOURCE);
    for (unsigned int p = 0U; p < STREAM_LEN / MPS; p++) {
      for (unsigned int i = 0U; i < MPS; i++) {
        pbl_test_assert_eq(buf[p * MPS + i], (uint8_t)(seq + round * 8U + p + i));
      }
    }
    s_cb->xfer_done(UDC, EP_SOURCE, STREAM_LEN, nullptr);
  }
  pbl_test_assert_eq(prv_stat(STAT_SOURCE_BYTES), 2 * STREAM_LEN);
}

static void prv_sink_fill(uint8_t seq, size_t len) {
  uint8_t *buf = QUEUED_BUF(EP_SINK);

  for (size_t p = 0U; p * MPS < len; p++) {
    for (size_t i = 0U; i < MPS && p * MPS + i < len; i++) {
      buf[p * MPS + i] = (uint8_t)(seq + p + i);
    }
  }
}

PBL_TEST(usb_test, sink) {
  prv_sink_fill(0U, STREAM_LEN);
  s_cb->xfer_done(UDC, EP_SINK, STREAM_LEN, nullptr);
  // A short transfer, its last packet partial
  prv_sink_fill(8U, 100U);
  s_cb->xfer_done(UDC, EP_SINK, 100, nullptr);
  pbl_test_assert_eq(prv_stat(STAT_SINK_BYTES), STREAM_LEN + 100);
  pbl_test_assert_eq(prv_stat(STAT_SINK_ERRORS), 0);

  // The sequence goes on from 10: a packet from 0 is wrong, once per packet
  prv_sink_fill(0U, 2U * MPS);
  s_cb->xfer_done(UDC, EP_SINK, 2 * MPS, nullptr);
  pbl_test_assert_eq(prv_stat(STAT_SINK_ERRORS), 2);

  // A reset starts the sequence over
  pbl_test_assert_eq(prv_request(VENDOR, REQ_RESET, 0U, 0U, 0U), 0);
  pbl_test_assert_eq(prv_stat(STAT_SINK_BYTES), 0);
  prv_sink_fill(0U, MPS);
  s_cb->xfer_done(UDC, EP_SINK, MPS, nullptr);
  pbl_test_assert_eq(prv_stat(STAT_SINK_ERRORS), 0);
}

PBL_TEST(usb_test, interrupt) {
  uint32_t seq = pbl_get_le32(QUEUED_DATA(EP_INT));

  s_cb->xfer_done(UDC, EP_INT, 16, nullptr);
  pbl_test_assert_eq(pbl_get_le32(QUEUED_DATA(EP_INT)), seq + 1U);
  s_cb->xfer_done(UDC, EP_INT, 16, nullptr);
  pbl_test_assert_eq(pbl_get_le32(QUEUED_DATA(EP_INT)), seq + 2U);
  pbl_test_assert_eq(prv_stat(STAT_INT_PACKETS), 2);

  // The sequence survives a reset of the statistics
  pbl_test_assert_eq(prv_request(VENDOR, REQ_RESET, 0U, 0U, 0U), 0);
  s_cb->xfer_done(UDC, EP_INT, 16, nullptr);
  pbl_test_assert_eq(pbl_get_le32(QUEUED_DATA(EP_INT)), seq + 3U);
}

PBL_TEST(usb_test, ignored_transfers) {
  QUEUED(EP_LOOP_IN) = -1;
  s_cb->xfer_done(UDC, EP_LOOP_OUT, -ECONNABORTED, nullptr);
  pbl_test_assert_eq(QUEUED(EP_LOOP_IN), -1);

  prv_configure(0U);
  s_cb->xfer_done(UDC, EP_LOOP_OUT, 10, nullptr);
  pbl_test_assert_eq(QUEUED(EP_LOOP_IN), -1);
}

PBL_TEST(usb_test, control) {
  uint8_t data[200];

  for (size_t i = 0U; i < sizeof(data); i++) {
    data[i] = (uint8_t)(i * 3U);
  }
  pbl_test_assert_eq(prv_request_out(VENDOR, REQ_WRITE, 0U, 0U, data, sizeof(data)), 0);
  pbl_test_assert_eq(prv_request_in(VENDOR, REQ_READ, sizeof(data), 0U, sizeof(data)),
                     sizeof(data));
  pbl_test_assert_mem_eq(s_in, data, sizeof(data));

  // The length of the data comes from wValue, cut to wLength
  pbl_test_assert_eq(prv_request_in(VENDOR, REQ_READ, sizeof(data), 0U, 10U), 10);
  pbl_test_assert_eq(prv_request_in(VENDOR, REQ_READ, 1024U, 0U, 1024U), 1024);
}

PBL_TEST(usb_test, invalid_requests) {
  pbl_test_assert_eq(prv_request(VENDOR, REQ_STALL, 0U, 0U, 0U), -1);
  pbl_test_assert_eq(prv_request(VENDOR, 0x42, 0U, 0U, 0U), -1);
  pbl_test_assert_eq(prv_request_in(VENDOR, REQ_WRITE, 0U, 0U, 1U), -1);
  pbl_test_assert_eq(prv_request_in(VENDOR, REQ_READ, 1025U, 0U, 1025U), -1);
  pbl_test_assert_eq(prv_request(VENDOR, REQ_READ, 1U, 0U, 1U), -1);
  pbl_test_assert_eq(prv_request_in(VENDOR, REQ_RESET, 0U, 0U, 1U), -1);
  pbl_test_assert_eq(prv_request(VENDOR, REQ_STATS, 0U, 0U, 0U), -1);
  pbl_test_assert_eq(
      prv_request_in(PBL_USB_TYPE_CLASS | PBL_USB_RECIP_INTERFACE, REQ_STATS, 0U, 0U, 20U), -1);
}
