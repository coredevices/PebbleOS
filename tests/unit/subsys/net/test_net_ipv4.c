/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"

static const struct pbl_net_ipv4_addr s_our_ip = {{192, 168, 1, 10}};
static const struct pbl_net_ipv4_addr s_peer_ip = {{192, 168, 1, 20}};
static const struct pbl_net_ipv4_addr s_other_ip = {{192, 168, 1, 30}};
static const struct pbl_net_ipv4_addr s_gw_ip = {{192, 168, 1, 1}};
static const struct pbl_net_ipv4_addr s_far_ip = {{8, 8, 8, 8}};

static size_t prv_arp(uint8_t *f, const uint8_t *eth_dst, uint16_t op, const uint8_t *sha,
                      const struct pbl_net_ipv4_addr *spa, const struct pbl_net_ipv4_addr *tpa) {
  size_t n = net_test_eth(f, eth_dst, sha, PBL_NET__ETHERTYPE_ARP);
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

// An IPv4 packet with an ICMP echo request of @p payload_len bytes
static size_t prv_ping(uint8_t *f, const uint8_t *eth_dst, const struct pbl_net_ipv4_addr *src,
                       const struct pbl_net_ipv4_addr *dst, size_t payload_len) {
  size_t n = net_test_eth(f, eth_dst, s_peer_mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];
  uint8_t *icmp = &ip[20];
  size_t icmp_len = 8U + payload_len;

  memset(ip, 0, 20U + icmp_len);
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(20U + icmp_len), &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_ICMP;
  memcpy(&ip[12], src->b, 4);
  memcpy(&ip[16], dst->b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, 20U)), &ip[10]);

  icmp[0] = 8U;
  pbl_put_be16(0x1234U, &icmp[4]);
  pbl_put_be16(1U, &icmp[6]);
  for (size_t i = 0; i < payload_len; i++) {
    icmp[8 + i] = (uint8_t)i;
  }
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, icmp, icmp_len)), &icmp[2]);

  return n + 20U + icmp_len;
}

static void prv_fix_ip_cksum(uint8_t *f) {
  uint8_t *ip = &f[14];
  size_t hl = (size_t)(ip[0] & 0x0F) * 4U;

  pbl_put_be16(0U, &ip[10]);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, hl)), &ip[10]);
}

// The peer resolved in the cache, through a request of its own for us
static void prv_learn_peer(void) {
  uint8_t f[64];

  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &s_peer_ip, &s_our_ip));
  pbl_test_assert_eq(s_num_tx, 1);
  s_num_tx = 0;
}

static void prv_assert_echo_reply(int idx, size_t payload_len) {
  const uint8_t *f = s_tx[idx];
  const uint8_t *ip = &f[14];

  pbl_test_assert_eq(s_tx_len[idx], 14U + 20U + 8U + payload_len);
  pbl_test_assert(memcmp(f, s_peer_mac, 6) == 0);
  pbl_test_assert(memcmp(&f[6], s_our_mac, 6) == 0);
  pbl_test_assert_eq(pbl_get_be16(&f[12]), PBL_NET__ETHERTYPE_IPV4);
  pbl_test_assert_eq(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, 20U)), 0);
  pbl_test_assert(memcmp(&ip[12], s_our_ip.b, 4) == 0);
  pbl_test_assert(memcmp(&ip[16], s_peer_ip.b, 4) == 0);
  pbl_test_assert_eq(ip[20], 0U);
  pbl_test_assert_eq(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &ip[20], 8U + payload_len)), 0);
}

static int s_replies;

static void prv_replied(void) {
  s_replies++;
}

// The reply to the echo request sent as frame @p idx, from @p src, its identifier changed by
// @p id_xor
static size_t prv_echo_reply_to(uint8_t *f, int idx, const struct pbl_net_ipv4_addr *src,
                                uint16_t id_xor) {
  size_t len = s_tx_len[idx];
  uint8_t *ip = &f[14];
  uint8_t *icmp = &ip[20];

  memcpy(f, s_tx[idx], len);
  memcpy(f, s_our_mac, 6);
  memcpy(&f[6], s_peer_mac, 6);
  memcpy(&ip[12], src->b, 4);
  memcpy(&ip[16], s_our_ip.b, 4);
  prv_fix_ip_cksum(f);
  icmp[0] = 0U;
  pbl_put_be16(pbl_get_be16(&icmp[4]) ^ id_xor, &icmp[4]);
  pbl_put_be16(0U, &icmp[2]);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, icmp, len - 34U)), &icmp[2]);

  return len;
}

PBL_TEST_SETUP(net_ipv4) {
  net_test_setup();
  pbl_net__arp_reset(&s_nif);
  pbl_net__icmpv4_reset();
  pbl_net__ping_reset();
  s_replies = 0;
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = s_our_ip;
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
  s_nif.ipv4_gw = s_gw_ip;
}

PBL_TEST_TEARDOWN(net_ipv4) {
  pbl_net__arp_reset(&s_nif);
  net_test_assert_no_leak();
}

PBL_TEST(net_ipv4, arp_request_for_us_is_answered) {
  uint8_t f[64];
  const uint8_t *r;

  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &s_peer_ip, &s_our_ip));

  pbl_test_assert_eq(s_num_tx, 1);
  r = s_tx[0];
  pbl_test_assert(memcmp(r, s_peer_mac, 6) == 0);
  pbl_test_assert_eq(pbl_get_be16(&r[12]), PBL_NET__ETHERTYPE_ARP);
  pbl_test_assert_eq(pbl_get_be16(&r[20]), 2U);
  pbl_test_assert(memcmp(&r[22], s_our_mac, 6) == 0);
  pbl_test_assert(memcmp(&r[28], s_our_ip.b, 4) == 0);
  pbl_test_assert(memcmp(&r[32], s_peer_mac, 6) == 0);
  pbl_test_assert(memcmp(&r[38], s_peer_ip.b, 4) == 0);
}

PBL_TEST(net_ipv4, arp_for_others_is_not_learned) {
  uint8_t f[64];

  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &s_peer_ip, &s_other_ip));
  pbl_test_assert_eq(s_num_tx, 0);

  // Sending to the peer then needs a request
  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 4U));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(memcmp(s_tx[0], s_bcast_mac, 6) == 0);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_ARP);
}

PBL_TEST(net_ipv4, arp_cannot_be_redirected_by_others_traffic) {
  const uint8_t evil[6] = {0x02, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE};
  uint8_t f[128];

  prv_learn_peer();

  // A gratuitous ARP claiming the peer's address, and a reply sent to someone else
  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, evil, &s_peer_ip, &s_peer_ip));
  net_test_rx(f, prv_arp(f, s_bcast_mac, 2U, evil, &s_peer_ip, &s_other_ip));

  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 4U));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(memcmp(s_tx[0], s_peer_mac, 6) == 0);
}

PBL_TEST(net_ipv4, arp_bad_senders_ignored) {
  const uint8_t mcast[6] = {0x01, 0x00, 0x5E, 0x00, 0x00, 0x01};
  const struct pbl_net_ipv4_addr zero = {{0, 0, 0, 0}};
  const struct pbl_net_ipv4_addr loop = {{127, 0, 0, 1}};
  const struct pbl_net_ipv4_addr bcast = {{192, 168, 1, 255}};
  uint8_t f[64];

  net_test_rx(f, prv_arp(f, s_bcast_mac, 2U, s_peer_mac, &zero, &s_our_ip));
  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &loop, &s_our_ip));
  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &bcast, &s_our_ip));
  // A multicast sender in the ARP body, from a unicast frame source
  size_t n = prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &s_peer_ip, &s_our_ip);
  memcpy(&f[22], mcast, 6);
  net_test_rx(f, n);

  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv4, arp_probe_for_us_is_answered) {
  const struct pbl_net_ipv4_addr zero = {{0, 0, 0, 0}};
  const uint8_t mcast[6] = {0x01, 0x00, 0x5E, 0x00, 0x00, 0x01};
  uint8_t f[128];
  const uint8_t *r;

  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &zero, &s_our_ip));

  pbl_test_assert_eq(s_num_tx, 1);
  r = s_tx[0];
  pbl_test_assert(memcmp(r, s_peer_mac, 6) == 0);
  pbl_test_assert_eq(pbl_get_be16(&r[20]), 2U);
  pbl_test_assert(memcmp(&r[28], s_our_ip.b, 4) == 0);
  pbl_test_assert(memcmp(&r[32], s_peer_mac, 6) == 0);
  pbl_test_assert(memcmp(&r[38], zero.b, 4) == 0);

  // Probes for other addresses, or from a multicast sender, are not answered
  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &zero, &s_other_ip));
  size_t n = prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &zero, &s_our_ip);
  memcpy(&f[22], mcast, 6);
  net_test_rx(f, n);
  pbl_test_assert_eq(s_num_tx, 1);

  // Nothing learned: the peer is still resolved with a request
  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[1][12]), PBL_NET__ETHERTYPE_ARP);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[1][20]), 1U);
}

PBL_TEST(net_ipv4, arp_conflict_counted) {
  uint8_t f[64];

  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &s_our_ip, &s_our_ip));
  pbl_test_assert_eq(s_nif.stats.arp_conflicts, 1);
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv4, arp_truncated_and_wrong_types) {
  uint8_t f[64];
  size_t n = prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &s_peer_ip, &s_our_ip);

  net_test_rx(f, n - 1U);
  f[19] = 5U;
  net_test_rx(f, n);
  f[19] = 4U;
  pbl_put_be16(3U, &f[20]);
  net_test_rx(f, n);

  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv4, ping_is_answered) {
  uint8_t f[1600];

  prv_learn_peer();
  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 56U));

  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(s_tx_flags[0], 0U);
  prv_assert_echo_reply(0, 56U);
  pbl_test_assert(memcmp(&s_tx[0][14 + 20 + 4], &f[14 + 20 + 4], 4U + 56U) == 0);
}

// The largest echo request that is not fragmented: the reply fills the MTU too
// With the controller inserting the checksums, they are left zero and the frame marked
PBL_TEST(net_ipv4, ping_reply_checksums_offloaded) {
  uint8_t f[1600];
  const uint8_t *ip = &s_tx[0][14];

  s_nif.tx_csum = true;
  prv_learn_peer();
  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 56U));

  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(s_tx_flags[0] & PBL_NET__BUF_TX_CSUM);
  pbl_test_assert_eq(pbl_get_be16(&ip[10]), 0U);
  pbl_test_assert_eq(pbl_get_be16(&ip[22]), 0U);
  pbl_test_assert_eq(ip[20], 0U);
}

PBL_TEST(net_ipv4, ping_of_mtu_size) {
  uint8_t f[1600];

  prv_learn_peer();
  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 1472U));

  pbl_test_assert_eq(s_num_tx, 1);
  prv_assert_echo_reply(0, 1472U);
}

PBL_TEST(net_ipv4, ping_waits_for_arp) {
  uint8_t f[128];

  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_ARP);

  net_test_rx(f, prv_arp(f, s_our_mac, 2U, s_peer_mac, &s_peer_ip, &s_our_ip));
  pbl_test_assert_eq(s_num_tx, 2);
  prv_assert_echo_reply(1, 8U);
}

PBL_TEST(net_ipv4, arp_gives_up_and_frees) {
  uint8_t f[128];

  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  for (int i = 0; i < 5; i++) {
    s_now_ms += 1000U;
    pbl_net__arp_tick(&s_nif);
  }

  // The first request and two retries, then the waiting reply is dropped
  pbl_test_assert_eq(s_num_tx, 3);
  net_test_assert_no_leak();
}

PBL_TEST(net_ipv4, arp_keeps_one_packet_per_address) {
  uint8_t f[128];

  prv_learn_peer();
  pbl_net__arp_reset(&s_nif);
  for (int i = 0; i < 5; i++) {
    net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  }
  pbl_test_assert_eq(pbl_net__buf_available(PBL_NET__BUF_TX), CONFIG_NET_BUF_TX_COUNT - 1);

  net_test_rx(f, prv_arp(f, s_our_mac, 2U, s_peer_mac, &s_peer_ip, &s_our_ip));
  pbl_test_assert_eq(s_num_tx, 2);
}

PBL_TEST(net_ipv4, arp_waits_with_half_the_tx_buffers_at_most) {
  const struct pbl_net_ipv4_addr *senders[] = {&s_peer_ip, &s_other_ip, &s_gw_ip};
  uint8_t f[128];

  // Replies to hosts not resolved yet
  for (size_t i = 0; i < 3; i++) {
    net_test_rx(f, prv_ping(f, s_our_mac, senders[i], &s_our_ip, 8U));
  }

  pbl_test_assert(s_nif.stats.tx_dropped >= 1U);
  pbl_test_assert_eq(pbl_net__buf_available(PBL_NET__BUF_TX),
                     CONFIG_NET_BUF_TX_COUNT - PBL_NET__BUF_MAX_PARKED);

  // Which leaves buffers to answer with
  s_num_tx = 0;
  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_gw_mac, &s_gw_ip, &s_our_ip));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][20]), 2U);
}

PBL_TEST(net_ipv4, broadcast_ping_not_answered) {
  const struct pbl_net_ipv4_addr bcast = {{192, 168, 1, 255}};
  const struct pbl_net_ipv4_addr limited = {{255, 255, 255, 255}};
  uint8_t f[128];

  prv_learn_peer();
  net_test_rx(f, prv_ping(f, s_bcast_mac, &s_peer_ip, &bcast, 8U));
  net_test_rx(f, prv_ping(f, s_bcast_mac, &s_peer_ip, &limited, 8U));
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv4, malformed_packets_dropped) {
  const struct pbl_net_ipv4_addr loop = {{127, 0, 0, 1}};
  const struct pbl_net_ipv4_addr mcast = {{224, 0, 0, 1}};
  uint8_t f[256];
  size_t n;

  prv_learn_peer();

  // Bad header checksum
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);
  f[24] ^= 0xFFU;
  net_test_rx(f, n);

  // Header length below the minimum
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);
  f[14] = 0x44;
  net_test_rx(f, n);

  // Total length past the frame, and below the header
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);
  pbl_put_be16((uint16_t)(n - 14U + 1U), &f[16]);
  prv_fix_ip_cksum(f);
  net_test_rx(f, n);
  pbl_put_be16(19U, &f[16]);
  prv_fix_ip_cksum(f);
  net_test_rx(f, n);

  // Fragments, first and later
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);
  pbl_put_be16(0x2000U, &f[20]);
  prv_fix_ip_cksum(f);
  net_test_rx(f, n);
  pbl_put_be16(0x0001U, &f[20]);
  prv_fix_ip_cksum(f);
  net_test_rx(f, n);

  // Version 6 in an IPv4 frame
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);
  f[14] = 0x65;
  prv_fix_ip_cksum(f);
  net_test_rx(f, n);

  // Martian sources, our own address among them
  net_test_rx(f, prv_ping(f, s_our_mac, &loop, &s_our_ip, 8U));
  net_test_rx(f, prv_ping(f, s_our_mac, &mcast, &s_our_ip, 8U));
  net_test_rx(f, prv_ping(f, s_our_mac, &s_our_ip, &s_our_ip, 8U));

  // Not for us: no forwarding
  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_other_ip, 8U));

  // Truncated header
  net_test_rx(f, 14U + 19U);

  // Bad ICMP checksum
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);
  f[14 + 20 + 8] ^= 0xFFU;
  net_test_rx(f, n);

  pbl_test_assert_eq(s_num_tx, 0);
}

// A ping of 8 bytes with the 4 bytes of options @p opts
static size_t prv_ping_opts(uint8_t *f, const uint8_t opts[4]) {
  size_t n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);

  memmove(&f[14 + 24], &f[14 + 20], n - 14U - 20U);
  memcpy(&f[14 + 20], opts, 4);
  f[14] = 0x46;
  pbl_put_be16((uint16_t)(n - 14U + 4U), &f[16]);
  prv_fix_ip_cksum(f);

  return n + 4U;
}

PBL_TEST(net_ipv4, options) {
  uint8_t f[128];

  prv_learn_peer();

  // Skipped, a router alert among them
  net_test_rx(f, prv_ping_opts(f, (const uint8_t[4]){1, 1, 1, 0}));
  net_test_rx(f, prv_ping_opts(f, (const uint8_t[4]){0x94, 4, 0, 0}));
  net_test_rx(f, prv_ping_opts(f, (const uint8_t[4]){0x88, 4, 0, 0}));
  pbl_test_assert_eq(s_num_tx, 3);
  prv_assert_echo_reply(0, 8U);
  s_num_tx = 0;

  // Source routes, and options past the header or shorter than their own header
  net_test_rx(f, prv_ping_opts(f, (const uint8_t[4]){0x83, 3, 4, 1}));
  net_test_rx(f, prv_ping_opts(f, (const uint8_t[4]){1, 0x89, 3, 4}));
  net_test_rx(f, prv_ping_opts(f, (const uint8_t[4]){1, 0x88, 4, 0}));
  net_test_rx(f, prv_ping_opts(f, (const uint8_t[4]){1, 1, 1, 0x88}));
  net_test_rx(f, prv_ping_opts(f, (const uint8_t[4]){0x88, 1, 0, 0}));
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv4, link_padding_trimmed) {
  uint8_t f[128];
  size_t n;

  prv_learn_peer();
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 2U);
  memset(&f[n], 0xAA, 64U - n);
  net_test_rx(f, 64U);

  pbl_test_assert_eq(s_num_tx, 1);
  prv_assert_echo_reply(0, 2U);
}

PBL_TEST(net_ipv4, ethernet_filters) {
  const uint8_t other[6] = {0x02, 0x99, 0x99, 0x99, 0x99, 0x99};
  const uint8_t mcast[6] = {0x01, 0x00, 0x5E, 0x00, 0x00, 0x01};
  uint8_t f[128];
  size_t n;

  prv_learn_peer();

  net_test_rx(f, prv_ping(f, other, &s_peer_ip, &s_our_ip, 8U));
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);
  memcpy(&f[6], mcast, 6);
  net_test_rx(f, n);
  n = prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U);
  memcpy(&f[6], s_our_mac, 6);
  net_test_rx(f, n);
  net_test_rx(f, 13U);

  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv4, echo_replies_rate_limited) {
  uint8_t f[128];

  prv_learn_peer();
  for (int i = 0; i < 30; i++) {
    net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  }
  pbl_test_assert_eq(s_num_tx, 20);

  s_now_ms += 100U;
  for (int i = 0; i < 30; i++) {
    net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  }
  pbl_test_assert_eq(s_num_tx, 30);
}

PBL_TEST(net_ipv4, off_link_goes_to_the_gateway) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  uint8_t f[64];

  memset(pbl_net__buf_put(b, 8U), 0, 8U);
  pbl_test_assert_eq(pbl_net__ipv4_output(&s_nif, b, 253U, nullptr, &s_far_ip), 0);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(memcmp(&s_tx[0][38], s_gw_ip.b, 4) == 0);

  net_test_rx(f, prv_arp(f, s_our_mac, 2U, s_gw_mac, &s_gw_ip, &s_our_ip));
  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert(memcmp(s_tx[1], s_gw_mac, 6) == 0);
  pbl_test_assert(memcmp(&s_tx[1][14 + 16], s_far_ip.b, 4) == 0);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[1][14 + 6]), 0x4000U);
}

PBL_TEST(net_ipv4, no_gateway_no_route) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);

  s_nif.ipv4_gw = (struct pbl_net_ipv4_addr){{0, 0, 0, 0}};
  memset(pbl_net__buf_put(b, 8U), 0, 8U);
  pbl_test_assert_eq(pbl_net__ipv4_output(&s_nif, b, 253U, nullptr, &s_far_ip), -ENETUNREACH);
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv4, link_down_drops) {
  uint8_t f[128];

  prv_learn_peer();
  s_nif.link_up = false;
  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv4, too_big_for_the_mtu) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, 40U);
  uint8_t *p = pbl_net__buf_put(b, 1481U);

  pbl_test_assert(p != nullptr);
  memset(p, 0, 1481U);
  pbl_test_assert_eq(pbl_net__ipv4_output(&s_nif, b, 253U, nullptr, &s_peer_ip), -EMSGSIZE);
}

PBL_TEST(net_ipv4, ping_gets_its_reply) {
  const uint8_t *ip;
  uint8_t f[128];

  prv_learn_peer();
  pbl_test_assert_eq(pbl_net__ping_ipv4(&s_nif, &s_peer_ip, 7U, 16U, prv_replied), 0);
  pbl_test_assert_eq(s_num_tx, 1);
  ip = &s_tx[0][14];
  pbl_test_assert_eq(ip[9], PBL_NET__IP_PROTO_ICMP);
  pbl_test_assert(memcmp(&ip[16], s_peer_ip.b, 4) == 0);
  pbl_test_assert_eq(ip[20], 8U);
  pbl_test_assert_eq(pbl_get_be16(&ip[26]), 7U);
  pbl_test_assert_eq(s_tx_len[0], 14U + 20U + 8U + 16U);
  pbl_test_assert_eq(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &ip[20], 24U)), 0);

  pbl_test_assert_eq(pbl_net__ping_ipv4(&s_nif, &s_peer_ip, 8U, 16U, prv_replied), -EBUSY);

  net_test_rx(f, prv_echo_reply_to(f, 0, &s_peer_ip, 0U));
  pbl_test_assert_eq(s_replies, 1);
  net_test_rx(f, prv_echo_reply_to(f, 0, &s_peer_ip, 0U));
  pbl_test_assert_eq(s_replies, 1);
  pbl_net__ping_end();
}

PBL_TEST(net_ipv4, ping_ignores_other_replies) {
  uint8_t f[128];

  prv_learn_peer();
  pbl_test_assert_eq(pbl_net__ping_ipv4(&s_nif, &s_peer_ip, 1U, 8U, prv_replied), 0);

  net_test_rx(f, prv_echo_reply_to(f, 0, &s_peer_ip, 1U));
  net_test_rx(f, prv_echo_reply_to(f, 0, &s_other_ip, 0U));
  pbl_test_assert_eq(s_replies, 0);

  pbl_net__ping_end();
  net_test_rx(f, prv_echo_reply_to(f, 0, &s_peer_ip, 0U));
  pbl_test_assert_eq(s_replies, 0);
}

PBL_TEST(net_ipv4, ping_checks_its_size_and_address) {
  pbl_test_assert_eq(pbl_net__ping_ipv4(&s_nif, &s_peer_ip, 1U, 1473U, prv_replied), -EMSGSIZE);

  s_nif.ipv4_set = false;
  pbl_test_assert_eq(pbl_net__ping_ipv4(&s_nif, &s_peer_ip, 1U, 8U, prv_replied), -EADDRNOTAVAIL);
  s_nif.ipv4_set = true;

  // Not left waiting: another goes
  pbl_test_assert_eq(pbl_net__ping_ipv4(&s_nif, &s_peer_ip, 1U, 8U, prv_replied), 0);
  pbl_net__ping_end();
}

PBL_TEST(net_ipv4, arp_completes_after_the_address_goes) {
  uint8_t f[128];

  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  pbl_test_assert_eq(s_num_tx, 1);

  s_nif.ipv4_set = false;
  net_test_rx(f, prv_arp(f, s_our_mac, 2U, s_peer_mac, &s_peer_ip, &s_our_ip));
  pbl_test_assert_eq(s_num_tx, 2);
  prv_assert_echo_reply(1, 8U);
}

PBL_TEST(net_ipv4, arp_learns_nothing_else_without_an_address) {
  uint8_t f[128];

  s_nif.ipv4_set = false;
  net_test_rx(f, prv_arp(f, s_our_mac, 2U, s_peer_mac, &s_peer_ip, &s_our_ip));
  net_test_rx(f, prv_arp(f, s_bcast_mac, 1U, s_peer_mac, &s_peer_ip, &s_our_ip));
  pbl_test_assert_eq(s_num_tx, 0);

  // Nothing was learned: a packet to the peer asks for it again
  s_nif.ipv4_set = true;
  net_test_rx(f, prv_ping(f, s_our_mac, &s_peer_ip, &s_our_ip, 8U));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_ARP);
}

PBL_TEST(net_ipv4, link_local_destination_not_through_gateway) {
  static const struct pbl_net_ipv4_addr ll = {{169, 254, 7, 9}};
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);

  memset(pbl_net__buf_put(b, 8U), 0, 8U);
  pbl_test_assert_eq(pbl_net__ipv4_output(&s_nif, b, 253U, nullptr, &ll), 0);

  // It is the one asked for
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_ARP);
  pbl_test_assert_mem_eq(&s_tx[0][38], ll.b, 4);
}
