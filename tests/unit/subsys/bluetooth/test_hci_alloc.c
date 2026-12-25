/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "hci_alloc.h"

#include <errno.h>
#include <string.h>

#include <pbl/kernel/sem.h>

#include <fake_rtc.h>
#include <nimble/hci_common.h>
#include <nimble/transport.h>
#include <os/os_mbuf.h>
#include <pbl_test.h>

#define NUM_BUFS \
  (MYNEWT_VAL(BLE_TRANSPORT_ACL_FROM_HS_COUNT) + MYNEWT_VAL(BLE_TRANSPORT_ACL_FROM_LL_COUNT))

void os_mempool_module_init(void);
void ble_transport_init(void);

static struct hci_h4_sm s_h4sm;
static struct os_mbuf *s_held[NUM_BUFS];
static int s_num_held;
static int s_num_events;
static int s_num_dropped;
static uint16_t s_dropped_len;

uint64_t pbl_uptime_ms(void) {
  return (pbl_uptime_ticks() * 1000U) / pbl_ms_to_ticks(1000U);
}

/* The semaphore: a wait passes its time, and the host may free a buffer meanwhile */

static bool s_host_frees;
static int s_num_waits;
static uint64_t s_waited_ticks;

static void prv_host_free(void) {
  pbl_test_assert_gt(s_num_held, 0);
  os_mbuf_free_chain(s_held[--s_num_held]);
}

int pbl_sem_take(struct pbl_sem *s, pbl_timeout_t timeout) {
  s_num_waits++;
  if (s_host_frees) {
    prv_host_free();
    return 0;
  }
  s_waited_ticks += timeout.ticks;
  fake_rtc_increment_ticks(timeout.ticks);
  return -EAGAIN;
}

/* The host, which holds the ACL data it gets */

static int prv_frame(uint8_t pkt_type, void *data) {
  if (pkt_type == HCI_H4_EVT) {
    s_num_events++;
    ble_transport_free(data);
    return 0;
  }

  if (nimble_hci__alloc_is_sink(data)) {
    s_num_dropped++;
    s_dropped_len = OS_MBUF_PKTLEN((struct os_mbuf *)data);
    return 0;
  }

  pbl_test_assert_lt(s_num_held, NUM_BUFS);
  s_held[s_num_held++] = data;
  return 0;
}

static void prv_rx(const uint8_t *data, uint16_t len) {
  while (len > 0U) {
    int consumed = hci_h4_sm_rx(&s_h4sm, data, len);

    pbl_test_assert_gt(consumed, 0);
    data += consumed;
    len -= consumed;
  }
}

static void prv_rx_acl(uint8_t payload_len) {
  uint8_t pkt[5 + UINT8_MAX] = {HCI_H4_ACL, 0x01, 0x20, payload_len, 0x00};

  prv_rx(pkt, 5U + payload_len);
}

static void prv_rx_evt(void) {
  /* Disconnection Complete */
  static const uint8_t s_evt[] = {HCI_H4_EVT, 0x05, 0x04, 0x00, 0x01, 0x00, 0x13};

  prv_rx(s_evt, sizeof(s_evt));
}

static void prv_fill(void) {
  /* All but the sink */
  for (int i = 0; i < NUM_BUFS - 1; i++) {
    prv_rx_acl(20);
  }
  pbl_test_assert_eq(s_num_held, NUM_BUFS - 1);
  pbl_test_assert_eq(s_num_waits, 0);
}

PBL_TEST_SETUP(hci_alloc) {
  fake_rtc_init(0, 0);
  s_num_held = 0;
  s_num_events = 0;
  s_num_dropped = 0;
  s_host_frees = false;
  s_num_waits = 0;
  s_waited_ticks = 0;

  os_mempool_module_init();
  ble_transport_init();
  nimble_hci__alloc_init();
  hci_h4_sm_init(&s_h4sm, &nimble_hci__allocs_from_ll, prv_frame);
}

PBL_TEST_TEARDOWN(hci_alloc) {
  /* Also lets the allocator wait again */
  while (s_num_held > 0) {
    prv_host_free();
  }
  prv_rx_acl(1);
}

PBL_TEST(hci_alloc, waits_for_the_host_to_free_a_buffer) {
  prv_fill();

  s_host_frees = true;
  prv_rx_acl(20);
  pbl_test_assert_eq(s_num_waits, 1);
  pbl_test_assert_eq(s_num_dropped, 0);
  pbl_test_assert_eq(s_num_held, NUM_BUFS - 1);
}

PBL_TEST(hci_alloc, drops_data_when_no_buffer_is_freed) {
  prv_fill();

  prv_rx_acl(251);
  pbl_test_assert_eq(s_num_dropped, 1);
  pbl_test_assert_eq(s_dropped_len, 4 + 251);
  pbl_test_assert_eq(s_waited_ticks, pbl_ms_to_ticks(1000));

  /* The events behind get through, with no more waits */
  s_num_waits = 0;
  prv_rx_evt();
  pbl_test_assert_eq(s_num_events, 1);
  prv_rx_acl(251);
  prv_rx_acl(10);
  pbl_test_assert_eq(s_num_dropped, 3);
  pbl_test_assert_eq(s_dropped_len, 4 + 10);
  pbl_test_assert_eq(s_num_waits, 0);
}

PBL_TEST(hci_alloc, recovers_once_a_buffer_is_freed) {
  prv_fill();
  prv_rx_acl(20);
  pbl_test_assert_eq(s_num_dropped, 1);

  prv_host_free();
  prv_rx_acl(20);
  pbl_test_assert_eq(s_num_dropped, 1);
  pbl_test_assert_eq(s_num_held, NUM_BUFS - 1);

  /* It waits anew when they run out again */
  s_num_waits = 0;
  prv_rx_acl(20);
  pbl_test_assert_gt(s_num_waits, 0);
  pbl_test_assert_eq(s_num_dropped, 2);
}
