/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "buf.h"
#include "cksum.h"
#include "net_private.h"
#include "rd.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/drivers/rng.h>

#include <pbl_test.h>

// A fake interface: what the stack sends is captured, frames are fed in by the test

#define NET_TEST_MAX_TX 32

// The one interface of the tests
#define s_nif (pbl_net__ifs[0])
static uint8_t s_tx[NET_TEST_MAX_TX][CONFIG_NET_BUF_SIZE];
static size_t s_tx_len[NET_TEST_MAX_TX];
static uint8_t s_tx_flags[NET_TEST_MAX_TX];
// The interface each went by
static uint8_t s_tx_if[NET_TEST_MAX_TX];
static int s_num_tx;
static uint64_t s_now_ms;
static uint32_t s_rng;

static const uint8_t s_our_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
static const uint8_t s_peer_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02};
static const uint8_t s_gw_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0xFE};
static const uint8_t s_bcast_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

uint64_t pbl_net__now_ms(void) {
  return s_now_ms;
}

bool pbl_net__lock(void) {
  return true;
}

void pbl_net__unlock(void) {
}

void pbl_net__tcp_kick(void) {
}

void pbl_net__event(struct pbl_net__if *nif, uint32_t events) {
}

const struct pbl_rng *const RNG = nullptr;

int pbl_rng_read(const struct pbl_rng *rng, void *buf, size_t len) {
  uint8_t *out = buf;

  for (size_t i = 0U; i < len; i += sizeof(s_rng)) {
    uint32_t word = s_rng++;

    memcpy(&out[i], &word, len - i < sizeof(word) ? len - i : sizeof(word));
  }

  return 0;
}

static int prv_capture(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  pbl_test_assert(s_num_tx < NET_TEST_MAX_TX);
  memcpy(s_tx[s_num_tx], pbl_net__buf_data(b), b->len);
  s_tx_len[s_num_tx] = b->len;
  s_tx_flags[s_num_tx] = b->flags;
  s_tx_if[s_num_tx] = nif->index;
  s_num_tx++;
  pbl_net__buf_free(b);
  return 0;
}

static uint8_t s_filter[2 + CONFIG_NET_IPV6_ADDRS + CONFIG_NET_MCAST_GROUPS][PBL_NET__MAC_LEN];
static size_t s_num_filter;

static void prv_set_filter(struct pbl_net__if *nif, const uint8_t (*mcast)[PBL_NET__MAC_LEN],
                           size_t num_mcast) {
  pbl_test_assert(num_mcast <= 2 + CONFIG_NET_IPV6_ADDRS + CONFIG_NET_MCAST_GROUPS);
  memcpy(s_filter, mcast, num_mcast * PBL_NET__MAC_LEN);
  s_num_filter = num_mcast;
}

static const struct pbl_net__if_ops s_capture_ops = {
  .send = prv_capture,
  .set_filter = prv_set_filter,
};

static void net_test_setup(void) {
  s_num_tx = 0;
  s_num_filter = 0;
  s_now_ms = 1000U;
  pbl_net__buf_init();
  pbl_net__pmtu_reset();
  pbl_net__if_reset();
  (void)pbl_net__if_add(&s_capture_ops, nullptr, s_our_mac, 1500U);
  s_nif.link_up = true;
}

[[maybe_unused]] static void net_test_assert_no_leak(void) {
  pbl_test_assert_eq(pbl_net__buf_available(PBL_NET__BUF_RX), CONFIG_NET_BUF_RX_COUNT);
  pbl_test_assert_eq(pbl_net__buf_available(PBL_NET__BUF_TX), CONFIG_NET_BUF_TX_COUNT);
}

// Feeds a frame in, as the driver of @p nif would
[[maybe_unused]] static void net_test_rx_on(struct pbl_net__if *nif, const void *frame,
                                            size_t len) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U);

  pbl_test_assert(b != nullptr);
  pbl_test_assert(len <= sizeof(b->data));
  memcpy(pbl_net__buf_put(b, len), frame, len);
  pbl_net__eth_input(nif, b);
}

[[maybe_unused]] static void net_test_rx(const void *frame, size_t len) {
  net_test_rx_on(&s_nif, frame, len);
}

[[maybe_unused]] static size_t net_test_eth(uint8_t *f, const uint8_t *dst, const uint8_t *src,
                                            uint16_t type) {
  memcpy(f, dst, 6);
  memcpy(&f[6], src, 6);
  pbl_put_be16(type, &f[12]);
  return 14U;
}
