/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/dns.h>

#define ETH_LEN 14U
#define IP4_LEN 20U
#define UDP_LEN 8U
#define BOOTP   (ETH_LEN + IP4_LEN + UDP_LEN)
#define OPTIONS 240U

#define DISCOVER 1U
#define OFFER    2U
#define REQUEST  3U
#define DECLINE  4U
#define ACK      5U
#define NAK      6U
#define RELEASE  7U

static const struct pbl_net_ipv4_addr s_server = {{192, 168, 1, 1}};
static const struct pbl_net_ipv4_addr s_offered = {{192, 168, 1, 50}};
static const uint8_t s_server_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x99};

// A DHCP message we sent, checked
struct sent {
  uint8_t type;
  uint32_t xid;
  uint16_t flags;
  struct pbl_net_ipv4_addr ciaddr;
  struct pbl_net_ipv4_addr src;
  struct pbl_net_ipv4_addr dst;
  struct pbl_net_ipv4_addr requested;
  struct pbl_net_ipv4_addr server_id;
  bool has_requested;
  bool has_server_id;
};

static struct sent prv_sent(int i) {
  const uint8_t *f = s_tx[i];
  const uint8_t *ip = &f[ETH_LEN];
  const uint8_t *udp = &ip[IP4_LEN];
  const uint8_t *m = &udp[UDP_LEN];
  size_t udp_len = s_tx_len[i] - ETH_LEN - IP4_LEN;
  struct sent s = {0};

  cl_assert(i < s_num_tx);
  cl_assert_equal_i(pbl_get_be16(&f[12]), PBL_NET__ETHERTYPE_IPV4);
  cl_assert_equal_i(ip[9], PBL_NET__IP_PROTO_UDP);
  cl_assert_equal_i(pbl_get_be16(&udp[0]), 68U);
  cl_assert_equal_i(pbl_get_be16(&udp[2]), 67U);
  memcpy(s.src.b, &ip[12], 4);
  memcpy(s.dst.b, &ip[16], 4);
  cl_assert_equal_i(pbl_net__ipv4_cksum(&s.src, &s.dst, PBL_NET__IP_PROTO_UDP, udp, udp_len), 0);

  cl_assert_equal_i(m[0], 1U);
  cl_assert(memcmp(&m[28], s_our_mac, 6) == 0);
  cl_assert_equal_i(pbl_get_be32(&m[236]), 0x63825363U);
  s.xid = pbl_get_be32(&m[4]);
  s.flags = pbl_get_be16(&m[10]);
  memcpy(s.ciaddr.b, &m[12], 4);

  for (size_t o = OPTIONS; o < udp_len - UDP_LEN && m[o] != 255U;) {
    if (m[o] == 0U) {
      o++;
      continue;
    }
    if (m[o] == 53U) {
      s.type = m[o + 2U];
    } else if (m[o] == 50U) {
      memcpy(s.requested.b, &m[o + 2U], 4);
      s.has_requested = true;
    } else if (m[o] == 54U) {
      memcpy(s.server_id.b, &m[o + 2U], 4);
      s.has_server_id = true;
    }
    o += 2U + m[o + 1U];
  }

  return s;
}

static struct sent prv_last(void) {
  cl_assert(s_num_tx > 0);
  return prv_sent(s_num_tx - 1);
}

// A message of the server, options given raw after the message type and server ID
static void prv_reply_raw(uint8_t type, uint32_t xid, const struct pbl_net_ipv4_addr *yiaddr,
                          const uint8_t *opts, size_t opts_len, bool with_server_id) {
  uint8_t f[600];
  size_t n = net_test_eth(f, s_bcast_mac, s_server_mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];
  uint8_t *udp = &ip[IP4_LEN];
  uint8_t *m = &udp[UDP_LEN];
  size_t o = OPTIONS;
  size_t udp_len;
  const struct pbl_net_ipv4_addr bcast = {{255, 255, 255, 255}};

  memset(ip, 0, IP4_LEN + UDP_LEN + 300U);
  m[0] = 2U;
  m[1] = 1U;
  m[2] = 6U;
  pbl_put_be32(xid, &m[4]);
  memcpy(&m[16], yiaddr->b, 4);
  memcpy(&m[28], s_our_mac, 6);
  pbl_put_be32(0x63825363U, &m[236]);

  m[o++] = 53U;
  m[o++] = 1U;
  m[o++] = type;
  if (with_server_id) {
    m[o++] = 54U;
    m[o++] = 4U;
    memcpy(&m[o], s_server.b, 4);
    o += 4U;
  }
  if (opts_len) {
    memcpy(&m[o], opts, opts_len);
  }
  o += opts_len;
  m[o++] = 255U;
  if (o < 300U) {
    o = 300U;
  }

  udp_len = UDP_LEN + o;
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(IP4_LEN + udp_len), &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_UDP;
  memcpy(&ip[12], s_server.b, 4);
  memcpy(&ip[16], bcast.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);
  pbl_put_be16(67U, &udp[0]);
  pbl_put_be16(68U, &udp[2]);
  pbl_put_be16((uint16_t)udp_len, &udp[4]);
  pbl_put_be16(pbl_net__ipv4_cksum(&s_server, &bcast, PBL_NET__IP_PROTO_UDP, udp, udp_len),
               &udp[6]);

  net_test_rx(f, n + IP4_LEN + udp_len);
}

// The usual options: a /24, the server as router and DNS server, a lease of @p lease_s
static void prv_reply(uint8_t type, uint32_t xid, uint32_t lease_s) {
  uint8_t opts[] = {1, 4, 255, 255, 255, 0, 3,  4, 192, 168, 1, 1,
                    6, 4, 192, 168, 1,   1, 51, 4, 0,   0,   0, 0};

  pbl_put_be32(lease_s, &opts[20]);
  prv_reply_raw(type, xid, &s_offered, opts, sizeof(opts), true);
}

static void prv_tick(uint64_t ms) {
  for (uint64_t t = 0U; t < ms; t += 1000U) {
    s_now_ms += 1000U;
    pbl_net__dhcp_tick(&s_nif);
  }
}

// An ARP message from the server's MAC address
static void prv_arp(uint16_t op, const struct pbl_net_ipv4_addr *spa,
                    const struct pbl_net_ipv4_addr *tpa) {
  uint8_t f[64];
  size_t n = net_test_eth(f, s_bcast_mac, s_server_mac, PBL_NET__ETHERTYPE_ARP);
  uint8_t *arp = &f[n];

  pbl_put_be16(1U, &arp[0]);
  pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &arp[2]);
  arp[4] = 6U;
  arp[5] = 4U;
  pbl_put_be16(op, &arp[6]);
  memcpy(&arp[8], s_server_mac, 6);
  memcpy(&arp[14], spa->b, 4);
  memset(&arp[18], 0, 6);
  memcpy(&arp[24], tpa->b, 4);
  net_test_rx(f, n + 28U);
}

// Link-local timers alone, through to an address taken
static void prv_link_local(void) {
  for (uint32_t t = 0U; t < 20000U && !s_nif.ipv4_set; t += 100U) {
    s_now_ms += 100U;
    pbl_net__ipv4ll_tick(&s_nif);
  }
  cl_assert(s_nif.ipv4_set && s_nif.ipv4_ll);
}

// The client through to bound: returns the xid of its request
static uint32_t prv_bound(uint32_t lease_s) {
  uint32_t xid;

  prv_tick(1000U);
  cl_assert_equal_i(prv_last().type, DISCOVER);
  xid = prv_last().xid;
  prv_reply(OFFER, xid, lease_s);
  prv_reply(ACK, xid, lease_s);
  prv_tick(7000U);
  cl_assert(s_nif.ipv4_set);

  // The server resolved, through an ARP request of its own for us
  prv_arp(1U, &s_server, &s_offered);
  s_num_tx = 0;

  return xid;
}

void test_net_dhcp__initialize(void) {
  net_test_setup();
  pbl_net__arp_reset(&s_nif);
  pbl_net__icmpv4_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_net__dhcp_reset(&s_nif);
  pbl_net__dns_reset();
  pbl_net__ipv4ll_reset(&s_nif);
  cl_assert_equal_i(pbl_net__random_init(), 0);
  pbl_net__dhcp_start(&s_nif);
}

void test_net_dhcp__cleanup(void) {
  pbl_net__dhcp_stop(&s_nif);
  pbl_net__ipv4ll_stop(&s_nif);
  pbl_net__arp_reset(&s_nif);
  net_test_assert_no_leak();
}

void test_net_dhcp__handshake(void) {
  struct pbl_net_sockaddr dns[2];
  struct sent s;
  uint32_t xid;

  prv_tick(1000U);
  s = prv_last();
  cl_assert_equal_i(s.type, DISCOVER);
  cl_assert_equal_i(s.flags, 0x8000U);
  cl_assert_equal_i(s.src.b[0], 0U);
  cl_assert_equal_i(s.dst.b[0], 255U);
  cl_assert(memcmp(s_tx[0], s_bcast_mac, 6) == 0);
  xid = s.xid;

  s_num_tx = 0;
  prv_reply(OFFER, xid, 3600U);
  s = prv_last();
  cl_assert_equal_i(s.type, REQUEST);
  cl_assert_equal_i(s.xid, xid);
  cl_assert(s.has_requested && memcmp(s.requested.b, s_offered.b, 4) == 0);
  cl_assert(s.has_server_id && memcmp(s.server_id.b, s_server.b, 4) == 0);

  // Taken only once nobody answers for the address: three probes from no address
  s_num_tx = 0;
  prv_reply(ACK, xid, 3600U);
  prv_tick(3000U);
  cl_assert_equal_i(s_num_tx, 3);
  for (int i = 0; i < 3; i++) {
    const uint8_t *arp = &s_tx[i][ETH_LEN];

    cl_assert_equal_i(pbl_get_be16(&s_tx[i][12]), PBL_NET__ETHERTYPE_ARP);
    cl_assert(memcmp(&arp[14], "\0\0\0\0", 4) == 0);
    cl_assert(memcmp(&arp[24], s_offered.b, 4) == 0);
  }
  cl_assert(!s_nif.ipv4_set);

  // Then announced, twice, 2 s apart, from the first 2 s after the last probe
  s_num_tx = 0;
  prv_tick(1000U);
  cl_assert(!s_nif.ipv4_set);
  prv_tick(1000U);
  cl_assert(s_nif.ipv4_set);
  prv_tick(2000U);
  cl_assert_equal_i(s_num_tx, 2);
  for (int i = 0; i < 2; i++) {
    const uint8_t *arp = &s_tx[i][ETH_LEN];

    cl_assert_equal_i(pbl_get_be16(&s_tx[i][12]), PBL_NET__ETHERTYPE_ARP);
    cl_assert(memcmp(&arp[14], s_offered.b, 4) == 0);
    cl_assert(memcmp(&arp[24], s_offered.b, 4) == 0);
  }
  cl_assert(memcmp(s_nif.ipv4_addr.b, s_offered.b, 4) == 0);
  cl_assert(memcmp(s_nif.ipv4_mask.b, "\xFF\xFF\xFF\x00", 4) == 0);
  cl_assert(memcmp(s_nif.ipv4_gw.b, s_server.b, 4) == 0);
  cl_assert_equal_i(pbl_net_get_dns(dns, 2), 1);
  cl_assert(memcmp(dns[0].ipv4.b, s_server.b, 4) == 0);
  cl_assert_equal_i(dns[0].port, 53U);
}

void test_net_dhcp__discover_backs_off(void) {
  uint64_t t[3];
  int n = 0;

  for (int i = 0; i < 30 && n < 3; i++) {
    int before = s_num_tx;

    prv_tick(1000U);
    if (s_num_tx != before) {
      t[n++] = s_now_ms;
    }
  }
  cl_assert_equal_i(n, 3);
  // 4 s then 8 s, a second either way
  cl_assert(t[1] - t[0] >= 3000U && t[1] - t[0] <= 5000U);
  cl_assert(t[2] - t[1] >= 7000U && t[2] - t[1] <= 9000U);
}

void test_net_dhcp__replies_checked(void) {
  static const uint8_t overload[] = {52, 1, 3};
  static const uint8_t past_end[] = {1, 40, 255, 255};
  static const uint8_t bad_mask[] = {1, 4, 255, 0, 255, 0};
  static const uint8_t long_mask[] = {1, 4, 255, 255, 255, 254};
  const struct pbl_net_ipv4_addr net = {{192, 168, 1, 0}};
  const struct pbl_net_ipv4_addr bcast = {{192, 168, 1, 255}};
  uint32_t xid;

  prv_tick(1000U);
  xid = prv_last().xid;
  s_num_tx = 0;

  prv_reply(OFFER, xid + 1U, 3600U);
  prv_reply_raw(OFFER, xid, &s_offered, overload, sizeof(overload), true);
  prv_reply_raw(OFFER, xid, &s_offered, past_end, sizeof(past_end), true);
  prv_reply_raw(OFFER, xid, &s_offered, bad_mask, sizeof(bad_mask), true);
  prv_reply_raw(OFFER, xid, &s_offered, long_mask, sizeof(long_mask), true);
  prv_reply_raw(OFFER, xid, &s_offered, nullptr, 0U, false);
  prv_reply_raw(OFFER, xid, &net, (const uint8_t[]){1, 4, 255, 255, 255, 0, 51, 4, 0, 0, 1, 0}, 12U,
                true);
  prv_reply_raw(OFFER, xid, &bcast, (const uint8_t[]){1, 4, 255, 255, 255, 0, 51, 4, 0, 0, 1, 0},
                12U, true);
  // No lease time
  prv_reply_raw(OFFER, xid, &s_offered, (const uint8_t[]){1, 4, 255, 255, 255, 0}, 6U, true);
  // An ACK while selecting
  prv_reply(ACK, xid, 3600U);
  cl_assert_equal_i(s_num_tx, 0);

  prv_reply(OFFER, xid, 3600U);
  cl_assert_equal_i(prv_last().type, REQUEST);
}

void test_net_dhcp__router_off_the_network_left_out(void) {
  static const uint8_t opts[] = {1, 4, 255, 255, 255, 0, 3, 4, 10, 0, 0, 1, 51, 4, 0, 0, 14, 16};
  uint32_t xid;

  prv_tick(1000U);
  xid = prv_last().xid;
  prv_reply_raw(OFFER, xid, &s_offered, opts, sizeof(opts), true);
  prv_reply_raw(ACK, xid, &s_offered, opts, sizeof(opts), true);
  prv_tick(5000U);
  cl_assert(s_nif.ipv4_set);
  cl_assert_equal_i(s_nif.ipv4_gw.b[0], 0U);
}

void test_net_dhcp__address_in_use_declined(void) {
  uint8_t f[64];
  size_t n = net_test_eth(f, s_bcast_mac, s_server_mac, PBL_NET__ETHERTYPE_ARP);
  uint8_t *arp = &f[n];
  uint32_t xid;

  prv_tick(1000U);
  xid = prv_last().xid;
  prv_reply(OFFER, xid, 3600U);
  prv_reply(ACK, xid, 3600U);
  prv_tick(1000U);

  // Another host answers for it
  pbl_put_be16(1U, &arp[0]);
  pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &arp[2]);
  arp[4] = 6U;
  arp[5] = 4U;
  pbl_put_be16(2U, &arp[6]);
  memcpy(&arp[8], s_server_mac, 6);
  memcpy(&arp[14], s_offered.b, 4);
  memcpy(&arp[18], s_our_mac, 6);
  memset(&arp[24], 0, 4);
  net_test_rx(f, n + 28U);

  s_num_tx = 0;
  prv_tick(1000U);
  cl_assert_equal_i(prv_last().type, DECLINE);
  cl_assert(prv_last().has_requested);
  cl_assert(!s_nif.ipv4_set);

  // Again from the start, after a while
  s_num_tx = 0;
  prv_tick(9000U);
  cl_assert_equal_i(s_num_tx, 0);
  prv_tick(2000U);
  cl_assert_equal_i(prv_last().type, DISCOVER);
  cl_assert(prv_last().xid != xid);
}

void test_net_dhcp__nak_starts_over(void) {
  uint32_t xid;

  prv_tick(1000U);
  xid = prv_last().xid;
  prv_reply(OFFER, xid, 3600U);
  s_num_tx = 0;
  prv_reply(NAK, xid, 0U);
  prv_tick(5000U);
  cl_assert_equal_i(prv_last().type, DISCOVER);
}

void test_net_dhcp__renewed_rebound_and_expired(void) {
  struct pbl_net_sockaddr dns[2];
  struct sent s;

  (void)prv_bound(100U);

  // Renewing at half the lease from the request, with the server, from our address
  prv_tick(42000U);
  cl_assert_equal_i(s_num_tx, 0);
  prv_tick(2000U);
  s = prv_last();
  cl_assert_equal_i(s.type, REQUEST);
  cl_assert(memcmp(s.ciaddr.b, s_offered.b, 4) == 0);
  cl_assert(memcmp(s.src.b, s_offered.b, 4) == 0);
  cl_assert(memcmp(s.dst.b, s_server.b, 4) == 0);
  cl_assert(!s.has_requested && !s.has_server_id);

  // Rebinding at seven eighths, with any server
  s_num_tx = 0;
  prv_tick(37000U);
  s = prv_last();
  cl_assert_equal_i(s.type, REQUEST);
  cl_assert_equal_i(s.dst.b[0], 255U);

  // Expired: the address and the DNS servers go, and it starts over
  s_num_tx = 0;
  prv_tick(14000U);
  cl_assert(!s_nif.ipv4_set);
  cl_assert_equal_i(pbl_net_get_dns(dns, 2), 0);
  prv_tick(2000U);
  cl_assert_equal_i(prv_last().type, DISCOVER);
}

void test_net_dhcp__short_lease_kept(void) {
  // Bound 7 s after the request, the address goes 20 s after it
  (void)prv_bound(20U);
  prv_tick(12000U);
  cl_assert(s_nif.ipv4_set);
  prv_tick(2000U);
  cl_assert(!s_nif.ipv4_set);
}

void test_net_dhcp__nak_while_rebinding_from_any_server(void) {
  static const uint8_t other[] = {54, 4, 192, 168, 1, 2};
  struct sent s;

  (void)prv_bound(100U);
  prv_tick(82000U);
  s = prv_last();
  cl_assert_equal_i(s.type, REQUEST);
  cl_assert_equal_i(s.dst.b[0], 255U);

  prv_reply_raw(NAK, s.xid, &(struct pbl_net_ipv4_addr){0}, other, sizeof(other), false);
  cl_assert(!s_nif.ipv4_set);
}

void test_net_dhcp__nak_while_renewing_from_the_server_only(void) {
  static const uint8_t other[] = {54, 4, 192, 168, 1, 2};
  struct sent s;

  (void)prv_bound(100U);
  prv_tick(44000U);
  s = prv_last();
  cl_assert_equal_i(s.type, REQUEST);

  prv_reply_raw(NAK, s.xid, &(struct pbl_net_ipv4_addr){0}, other, sizeof(other), false);
  cl_assert(s_nif.ipv4_set);
  prv_reply(NAK, s.xid, 0U);
  cl_assert(!s_nif.ipv4_set);
}

void test_net_dhcp__renewal_acked(void) {
  struct sent s;

  (void)prv_bound(100U);
  prv_tick(44000U);
  s = prv_last();
  cl_assert_equal_i(s.type, REQUEST);
  prv_reply(ACK, s.xid, 100U);

  // The lease starts over from the request: no renewal before another half of it
  s_num_tx = 0;
  prv_tick(48000U);
  cl_assert_equal_i(s_num_tx, 0);
  cl_assert(s_nif.ipv4_set);
}

void test_net_dhcp__replaces_the_link_local_address(void) {
  struct pbl_net_ipv4_addr ll;

  pbl_net__dhcp_stop(&s_nif);
  pbl_net__ipv4ll_start(&s_nif);
  prv_link_local();
  ll = s_nif.ipv4_addr;

  // Kept until the lease comes
  pbl_net__dhcp_start(&s_nif);
  cl_assert(s_nif.ipv4_set && s_nif.ipv4_ll);
  prv_bound(3600U);
  cl_assert(!s_nif.ipv4_ll);
  cl_assert(memcmp(s_nif.ipv4_addr.b, s_offered.b, 4) == 0);

  // Link-local neither announces nor defends its old address any more
  prv_arp(1U, &ll, &ll);
  for (int i = 0; i < 100; i++) {
    s_now_ms += 100U;
    pbl_net__ipv4ll_tick(&s_nif);
  }
  cl_assert_equal_i(s_num_tx, 0);
  cl_assert(memcmp(s_nif.ipv4_addr.b, s_offered.b, 4) == 0);
}

// Runs both timers in 100 ms steps for @p ms
static void prv_run_both(uint32_t ms) {
  for (uint32_t t = 0U; t < ms; t += 100U) {
    s_now_ms += 100U;
    pbl_net__dhcp_tick(&s_nif);
    pbl_net__ipv4ll_tick(&s_nif);
  }
}

void test_net_dhcp__link_local_while_waiting(void) {
  struct sent s;

  // No server answers: a link-local address after 5 s
  prv_run_both(4900U);
  cl_assert(!s_nif.ipv4_set);
  for (int i = 0; i < s_num_tx; i++) {
    cl_assert_equal_i(prv_sent(i).type, DISCOVER);
  }
  prv_run_both(15000U);
  cl_assert(s_nif.ipv4_set && s_nif.ipv4_ll);

  // DHCP goes on from no address, and its lease replaces the link-local one
  s_num_tx = 0;
  prv_run_both(20000U);
  s = prv_last();
  cl_assert_equal_i(s.type, DISCOVER);
  cl_assert_equal_i(s.src.b[0], 0U);
  prv_reply(OFFER, s.xid, 3600U);
  s = prv_last();
  cl_assert_equal_i(s.type, REQUEST);
  cl_assert_equal_i(s.src.b[0], 0U);
  prv_reply(ACK, s.xid, 3600U);
  prv_run_both(7000U);
  cl_assert(s_nif.ipv4_set && !s_nif.ipv4_ll);
  cl_assert(memcmp(s_nif.ipv4_addr.b, s_offered.b, 4) == 0);
}

void test_net_dhcp__link_local_once_the_lease_is_lost(void) {
  (void)prv_bound(20U);

  // Expired, and no server answers
  prv_run_both(15000U);
  cl_assert(!s_nif.ipv4_set);
  prv_run_both(15000U);
  cl_assert(s_nif.ipv4_set && s_nif.ipv4_ll);
}

void test_net_dhcp__stopped_link_local_takes_its_address_again(void) {
  struct pbl_net_ipv4_addr ll;

  pbl_net__dhcp_stop(&s_nif);
  pbl_net__ipv4ll_start(&s_nif);
  prv_link_local();
  ll = s_nif.ipv4_addr;

  pbl_net__dhcp_start(&s_nif);
  prv_bound(3600U);

  pbl_net__dhcp_stop(&s_nif);
  cl_assert_equal_i(prv_last().type, RELEASE);
  cl_assert(!s_nif.ipv4_set);

  pbl_net__ipv4ll_start(&s_nif);
  prv_link_local();
  cl_assert(memcmp(s_nif.ipv4_addr.b, ll.b, 4) == 0);
}

void test_net_dhcp__release_waits_for_arp_after_the_address_goes(void) {
  const uint8_t *f;

  prv_bound(3600U);
  pbl_net__arp_reset(&s_nif);

  pbl_net__dhcp_stop(&s_nif);
  cl_assert(!s_nif.ipv4_set);
  cl_assert_equal_i(s_num_tx, 1);
  cl_assert_equal_i(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_ARP);

  prv_arp(2U, &s_server, &s_offered);
  cl_assert_equal_i(s_num_tx, 2);
  f = s_tx[1];
  cl_assert(memcmp(f, s_server_mac, 6) == 0);
  cl_assert_equal_i(prv_last().type, RELEASE);
  cl_assert(memcmp(prv_last().src.b, s_offered.b, 4) == 0);
}

void test_net_dhcp__conflict_counted_once(void) {
  const struct pbl_net_ipv4_addr none = {0};
  uint32_t xid;

  prv_tick(1000U);
  xid = prv_last().xid;
  prv_reply(OFFER, xid, 3600U);
  prv_reply(ACK, xid, 3600U);

  // Another host answers for the address, twice
  prv_arp(2U, &s_offered, &none);
  prv_arp(2U, &s_offered, &none);
  cl_assert_equal_i(s_nif.stats.arp_conflicts, 1);
}
