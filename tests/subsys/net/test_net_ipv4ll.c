/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"

#define ARP_OP_REQUEST 1U
#define ARP_OP_REPLY   2U

static const struct pbl_net_ipv4_addr s_zero_ip;

static size_t prv_arp(uint8_t *f, uint16_t op, const uint8_t *sha,
                      const struct pbl_net_ipv4_addr *spa, const struct pbl_net_ipv4_addr *tpa) {
  size_t n = net_test_eth(f, s_bcast_mac, sha, PBL_NET__ETHERTYPE_ARP);
  uint8_t *p = &f[n];

  pbl_put_be16(1U, &p[0]);
  pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &p[2]);
  p[4] = 6U;
  p[5] = 4U;
  pbl_put_be16(op, &p[6]);
  memcpy(&p[8], sha, 6);
  memcpy(&p[14], spa->b, 4);
  memset(&p[18], 0, 6);
  memcpy(&p[24], tpa->b, 4);

  return n + 28U;
}

static void prv_rx_arp(uint16_t op, const uint8_t *sha, const struct pbl_net_ipv4_addr *spa,
                       const struct pbl_net_ipv4_addr *tpa) {
  uint8_t f[64] = {0};

  net_test_rx(f, prv_arp(f, op, sha, spa, tpa));
}

// The ARP packet sent as frame @p idx
static void prv_tx_arp(int idx, uint16_t *op, struct pbl_net_ipv4_addr *spa,
                       struct pbl_net_ipv4_addr *tpa) {
  const uint8_t *p = &s_tx[idx][14];

  cl_assert(idx < s_num_tx);
  cl_assert_equal_i(pbl_get_be16(&s_tx[idx][12]), PBL_NET__ETHERTYPE_ARP);
  *op = pbl_get_be16(&p[6]);
  memcpy(spa->b, &p[14], 4);
  memcpy(tpa->b, &p[24], 4);
}

static bool prv_ip_eq(struct pbl_net_ipv4_addr a, struct pbl_net_ipv4_addr b) {
  return memcmp(a.b, b.b, 4) == 0;
}

// Runs the timers in 100 ms steps for @p ms
static void prv_run(uint32_t ms) {
  for (uint32_t t = 0U; t < ms; t += 100U) {
    s_now_ms += 100U;
    pbl_net__ipv4ll_tick(&s_nif);
  }
}

// Runs until the next frame is sent, at most @p ms; returns whether one was
static bool prv_run_to_tx(uint32_t ms) {
  int sent = s_num_tx;

  for (uint32_t t = 0U; t < ms && s_num_tx == sent; t += 100U) {
    s_now_ms += 100U;
    pbl_net__ipv4ll_tick(&s_nif);
  }

  return s_num_tx > sent;
}

// The candidate address, from the next probe
static struct pbl_net_ipv4_addr prv_next_probe(void) {
  struct pbl_net_ipv4_addr spa, tpa;
  uint16_t op;

  cl_assert(prv_run_to_tx(70000U));
  prv_tx_arp(s_num_tx - 1, &op, &spa, &tpa);
  cl_assert_equal_i(op, ARP_OP_REQUEST);
  cl_assert(prv_ip_eq(spa, s_zero_ip));
  cl_assert(memcmp(s_tx[s_num_tx - 1], s_bcast_mac, 6) == 0);

  return tpa;
}

void test_net_ipv4ll__initialize(void) {
  net_test_setup();
  pbl_net__arp_reset(&s_nif);
  pbl_net__ipv4ll_reset(&s_nif);
}

void test_net_ipv4ll__cleanup(void) {
  pbl_net__ipv4ll_stop(&s_nif);
  pbl_net__arp_reset(&s_nif);
  net_test_assert_no_leak();
}

void test_net_ipv4ll__probes_then_takes_the_address(void) {
  struct pbl_net_ipv4_addr cand, spa, tpa;
  uint16_t op;

  pbl_net__ipv4ll_start(&s_nif);

  cand = prv_next_probe();
  cl_assert_equal_i(cand.b[0], 169U);
  cl_assert_equal_i(cand.b[1], 254U);
  cl_assert(cand.b[2] >= 1U && cand.b[2] <= 254U);
  cl_assert(prv_ip_eq(prv_next_probe(), cand));
  cl_assert(prv_ip_eq(prv_next_probe(), cand));
  cl_assert(!s_nif.ipv4_set);

  // Two announcements once nobody objected
  cl_assert(prv_run_to_tx(3000U));
  cl_assert(s_nif.ipv4_set);
  cl_assert(s_nif.ipv4_ll);
  cl_assert(prv_ip_eq(s_nif.ipv4_addr, cand));
  cl_assert(prv_ip_eq(s_nif.ipv4_mask, (struct pbl_net_ipv4_addr){{255, 255, 0, 0}}));
  prv_tx_arp(s_num_tx - 1, &op, &spa, &tpa);
  cl_assert(prv_ip_eq(spa, cand) && prv_ip_eq(tpa, cand));
  cl_assert(prv_run_to_tx(3000U));
  cl_assert(!prv_run_to_tx(30000U));
  cl_assert_equal_i(s_num_tx, 5);
}

void test_net_ipv4ll__first_candidate_comes_from_the_mac(void) {
  struct pbl_net_ipv4_addr first;

  pbl_net__ipv4ll_start(&s_nif);
  first = prv_next_probe();

  pbl_net__ipv4ll_stop(&s_nif);
  pbl_net__ipv4ll_reset(&s_nif);
  s_rng += 1000U;
  pbl_net__ipv4ll_start(&s_nif);
  cl_assert(prv_ip_eq(prv_next_probe(), first));
}

void test_net_ipv4ll__nothing_sent_while_the_link_is_down(void) {
  s_nif.link_up = false;
  pbl_net__ipv4ll_start(&s_nif);
  prv_run(20000U);
  cl_assert_equal_i(s_num_tx, 0);

  s_nif.link_up = true;
  (void)prv_next_probe();
}

void test_net_ipv4ll__address_in_use_picks_another(void) {
  struct pbl_net_ipv4_addr cand;

  pbl_net__ipv4ll_start(&s_nif);
  cand = prv_next_probe();

  prv_rx_arp(ARP_OP_REPLY, s_peer_mac, &cand, &s_zero_ip);
  cl_assert_equal_i(s_nif.stats.arp_conflicts, 1);
  cl_assert(!prv_ip_eq(prv_next_probe(), cand));
  cl_assert(!s_nif.ipv4_set);
}

void test_net_ipv4ll__another_host_probing_it_picks_another(void) {
  struct pbl_net_ipv4_addr cand;

  pbl_net__ipv4ll_start(&s_nif);
  cand = prv_next_probe();

  prv_rx_arp(ARP_OP_REQUEST, s_peer_mac, &s_zero_ip, &cand);
  cl_assert(!prv_ip_eq(prv_next_probe(), cand));
}

void test_net_ipv4ll__own_packets_are_no_conflict(void) {
  struct pbl_net_ipv4_addr cand;

  pbl_net__ipv4ll_start(&s_nif);
  cand = prv_next_probe();

  prv_rx_arp(ARP_OP_REQUEST, s_our_mac, &s_zero_ip, &cand);
  cl_assert_equal_i(s_nif.stats.arp_conflicts, 0);
  cl_assert(prv_ip_eq(prv_next_probe(), cand));
}

void test_net_ipv4ll__conflicts_are_rate_limited(void) {
  pbl_net__ipv4ll_start(&s_nif);

  for (int i = 0; i < 10; i++) {
    struct pbl_net_ipv4_addr cand = prv_next_probe();

    prv_rx_arp(ARP_OP_REPLY, s_peer_mac, &cand, &s_zero_ip);
  }

  prv_run(59000U);
  cl_assert_equal_i(s_num_tx, 10);
  (void)prv_next_probe();
}

static struct pbl_net_ipv4_addr prv_take(void) {
  pbl_net__ipv4ll_start(&s_nif);
  for (int i = 0; i < 3; i++) {
    (void)prv_next_probe();
  }
  prv_run(8000U);
  cl_assert(s_nif.ipv4_set);
  s_num_tx = 0;

  return s_nif.ipv4_addr;
}

void test_net_ipv4ll__address_defended_once_then_given_up(void) {
  struct pbl_net_ipv4_addr ours = prv_take();
  struct pbl_net_ipv4_addr spa, tpa;
  uint16_t op;

  prv_rx_arp(ARP_OP_REQUEST, s_peer_mac, &ours, &ours);
  cl_assert(s_nif.ipv4_set);
  cl_assert_equal_i(s_num_tx, 1);
  prv_tx_arp(0, &op, &spa, &tpa);
  cl_assert(prv_ip_eq(spa, ours) && prv_ip_eq(tpa, ours));

  s_now_ms += 5000U;
  prv_rx_arp(ARP_OP_REQUEST, s_peer_mac, &ours, &ours);
  cl_assert(!s_nif.ipv4_set);
  cl_assert(!s_nif.ipv4_ll);
  cl_assert(!prv_ip_eq(prv_next_probe(), ours));
}

void test_net_ipv4ll__lost_address_not_used(void) {
  struct pbl_net_ipv4_addr ours = prv_take();
  const struct pbl_net_ipv4_addr peer = {{169U, 254U, 7U, 7U}};
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);

  // A packet waits for the peer to be resolved
  cl_assert(b != nullptr);
  cl_assert(pbl_net__buf_put(b, 20U) != nullptr);
  cl_assert_equal_i(pbl_net__arp_output(&s_nif, b, &peer), 0);

  // The address goes in a conflict
  prv_rx_arp(ARP_OP_REQUEST, s_peer_mac, &ours, &ours);
  s_now_ms += 5000U;
  prv_rx_arp(ARP_OP_REQUEST, s_peer_mac, &ours, &ours);
  cl_assert(!s_nif.ipv4_set);
  cl_assert(prv_ip_eq(s_nif.ipv4_addr, s_zero_ip));

  // Neither the request nor the packet goes from it
  s_num_tx = 0;
  for (int i = 0; i < 4; i++) {
    s_now_ms += 1000U;
    pbl_net__arp_tick(&s_nif);
  }
  prv_rx_arp(ARP_OP_REPLY, s_peer_mac, &peer, &ours);
  cl_assert_equal_i(s_num_tx, 0);
}

void test_net_ipv4ll__defended_again_after_the_interval(void) {
  struct pbl_net_ipv4_addr ours = prv_take();

  prv_rx_arp(ARP_OP_REQUEST, s_peer_mac, &ours, &ours);
  s_now_ms += 10000U;
  prv_rx_arp(ARP_OP_REQUEST, s_peer_mac, &ours, &ours);
  cl_assert(s_nif.ipv4_set);
  cl_assert_equal_i(s_num_tx, 2);
}

void test_net_ipv4ll__replies_are_broadcast(void) {
  struct pbl_net_ipv4_addr ours = prv_take();
  const struct pbl_net_ipv4_addr peer = {{169, 254, 9, 9}};
  struct pbl_net_ipv4_addr spa, tpa;
  uint16_t op;

  prv_rx_arp(ARP_OP_REQUEST, s_peer_mac, &peer, &ours);
  cl_assert_equal_i(s_num_tx, 1);
  prv_tx_arp(0, &op, &spa, &tpa);
  cl_assert_equal_i(op, ARP_OP_REPLY);
  cl_assert(prv_ip_eq(spa, ours) && prv_ip_eq(tpa, peer));
  cl_assert(memcmp(s_tx[0], s_bcast_mac, 6) == 0);
}

void test_net_ipv4ll__link_up_checks_the_address_again(void) {
  struct pbl_net_ipv4_addr ours = prv_take();

  pbl_net__ipv4ll_link_up(&s_nif);
  cl_assert(!s_nif.ipv4_set);
  cl_assert(prv_ip_eq(prv_next_probe(), ours));
}

void test_net_ipv4ll__stop_gives_the_address_up(void) {
  (void)prv_take();

  pbl_net__ipv4ll_stop(&s_nif);
  cl_assert(!s_nif.ipv4_set);
  prv_run(70000U);
  cl_assert_equal_i(s_num_tx, 0);
}

void test_net_ipv4ll__not_started_with_an_address_set(void) {
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = (struct pbl_net_ipv4_addr){{192, 168, 1, 10}};
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};

  pbl_net__ipv4ll_start(&s_nif);
  prv_run(70000U);
  cl_assert_equal_i(s_num_tx, 0);
  s_nif.ipv4_set = false;
}
