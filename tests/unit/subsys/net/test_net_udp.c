/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/socket.h>

#define ETH_LEN 14U
#define IP4_LEN 20U
#define IP6_LEN 40U
#define UDP_LEN 8U

#define ICMP_UNREACH   3U
#define ICMPV6_UNREACH 1U
#define ICMPV6_TOO_BIG 2U
#define NS             135U

static const struct pbl_net_ipv4_addr s_our_ip = {{192, 168, 1, 10}};
static const struct pbl_net_ipv4_addr s_peer_ip = {{192, 168, 1, 20}};
static const struct pbl_net_ipv4_addr s_other_ip = {{192, 168, 1, 30}};
static const struct pbl_net_ipv4_addr s_bcast_ip = {{192, 168, 1, 255}};

static const struct pbl_net_ipv6_addr s_peer_ll = {
  {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02}
};
static const struct pbl_net_ipv6_addr s_all_nodes = {
  {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01}
};
static struct pbl_net_ipv6_addr s_ll;

static int s_notified;
static bool s_queue_full;
static const uint8_t s_notify_msg = 0x5A;

// Notifications are counted instead of queued
int pbl_msgq_put(struct pbl_msgq *q, const void *msg, pbl_timeout_t timeout) {
  cl_assert_equal_i(*(const uint8_t *)msg, s_notify_msg);
  if (s_queue_full) {
    return -EAGAIN;
  }
  s_notified++;
  return 0;
}

static uint16_t prv_udp4_cksum(const struct pbl_net_ipv4_addr *src,
                               const struct pbl_net_ipv4_addr *dst, const uint8_t *udp,
                               size_t len) {
  uint8_t tail[4] = {0U, PBL_NET__IP_PROTO_UDP};
  uint32_t sum;

  pbl_put_be16((uint16_t)len, &tail[2]);
  sum = pbl_net__cksum_add(0U, src->b, 4U);
  sum = pbl_net__cksum_add(sum, dst->b, 4U);
  sum = pbl_net__cksum_add(sum, tail, sizeof(tail));
  sum = pbl_net__cksum_add(sum, udp, len);

  return pbl_net__cksum_finish(sum);
}

// A UDP datagram, its checksum filled in, then left as it is or zeroed
static size_t prv_udp4(uint8_t *f, const struct pbl_net_ipv4_addr *src,
                       const struct pbl_net_ipv4_addr *dst, uint16_t sport, uint16_t dport,
                       const void *payload, size_t len, bool no_cksum) {
  const uint8_t *eth_dst = dst->b[3] == 255U ? (const uint8_t *)s_bcast_mac : s_our_mac;
  size_t n = net_test_eth(f, eth_dst, s_peer_mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];
  uint8_t *udp = &ip[IP4_LEN];

  memset(ip, 0, IP4_LEN + UDP_LEN);
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(IP4_LEN + UDP_LEN + len), &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_UDP;
  memcpy(&ip[12], src->b, 4);
  memcpy(&ip[16], dst->b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);

  pbl_put_be16(sport, &udp[0]);
  pbl_put_be16(dport, &udp[2]);
  pbl_put_be16((uint16_t)(UDP_LEN + len), &udp[4]);
  memcpy(&udp[UDP_LEN], payload, len);
  if (!no_cksum) {
    pbl_put_be16(prv_udp4_cksum(src, dst, udp, UDP_LEN + len), &udp[6]);
  }

  return n + IP4_LEN + UDP_LEN + len;
}

static size_t prv_udp6(uint8_t *f, const uint8_t *eth_dst, const struct pbl_net_ipv6_addr *src,
                       const struct pbl_net_ipv6_addr *dst, uint16_t dport, const void *payload,
                       size_t len, bool no_cksum) {
  size_t n = net_test_eth(f, eth_dst, s_peer_mac, PBL_NET__ETHERTYPE_IPV6);
  uint8_t *ip = &f[n];
  uint8_t *udp = &ip[IP6_LEN];

  pbl_put_be32(0x60000000U, ip);
  pbl_put_be16((uint16_t)(UDP_LEN + len), &ip[4]);
  ip[6] = PBL_NET__IP_PROTO_UDP;
  ip[7] = 64;
  memcpy(&ip[8], src->b, 16);
  memcpy(&ip[24], dst->b, 16);

  pbl_put_be16(4000U, &udp[0]);
  pbl_put_be16(dport, &udp[2]);
  pbl_put_be16((uint16_t)(UDP_LEN + len), &udp[4]);
  pbl_put_be16(0U, &udp[6]);
  memcpy(&udp[UDP_LEN], payload, len);
  if (!no_cksum) {
    pbl_put_be16(pbl_net__ipv6_cksum(src, dst, PBL_NET__IP_PROTO_UDP, udp, UDP_LEN + len), &udp[6]);
  }

  return n + IP6_LEN + UDP_LEN + len;
}

// The peer resolved, through an ARP request of its own for us
static void prv_learn_peer4(void) {
  uint8_t f[64];
  size_t n = net_test_eth(f, s_bcast_mac, s_peer_mac, PBL_NET__ETHERTYPE_ARP);
  uint8_t *p = &f[n];

  pbl_put_be16(1U, &p[0]);
  pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &p[2]);
  p[4] = 6U;
  p[5] = 4U;
  pbl_put_be16(1U, &p[6]);
  memcpy(&p[8], s_peer_mac, 6);
  memcpy(&p[14], s_peer_ip.b, 4);
  memset(&p[18], 0, 6);
  memcpy(&p[24], s_our_ip.b, 4);
  net_test_rx(f, n + 28U);
  cl_assert_equal_i(s_num_tx, 1);
  s_num_tx = 0;
}

static void prv_tick(uint64_t ms) {
  s_now_ms += ms;
  pbl_net__nd_tick(&s_nif);
  pbl_net__mld_tick(&s_nif);
}

// The link-local address in use and the peer resolved, through a solicitation of its own for us
static void prv_ready6(void) {
  struct pbl_net_ipv6_addr group;
  uint8_t f[128], msg[32] = {NS};
  size_t n;

  pbl_net__ipv6_link_up(&s_nif);
  prv_tick(0U);
  prv_tick(1000U);
  s_ll = s_nif.ipv6_addrs[0].addr;
  prv_tick(4000U);
  prv_tick(4000U);
  s_num_tx = 0;

  pbl_net__ipv6_solicited_node(&s_ll, &group);
  memcpy(&msg[8], s_ll.b, 16);
  msg[24] = 1U;
  msg[25] = 1U;
  memcpy(&msg[26], s_peer_mac, 6);
  pbl_put_be16(pbl_net__ipv6_cksum(&s_peer_ll, &group, PBL_NET__IP_PROTO_ICMPV6, msg, 32U),
               &msg[2]);
  n = net_test_eth(f, (const uint8_t[6]){0x33, 0x33, 0xFF, group.b[13], group.b[14], group.b[15]},
                   s_peer_mac, PBL_NET__ETHERTYPE_IPV6);
  pbl_put_be32(0x60000000U, &f[n]);
  pbl_put_be16(32U, &f[n + 4]);
  f[n + 6] = PBL_NET__IP_PROTO_ICMPV6;
  f[n + 7] = 255U;
  memcpy(&f[n + 8], s_peer_ll.b, 16);
  memcpy(&f[n + 24], group.b, 16);
  memcpy(&f[n + IP6_LEN], msg, 32);
  net_test_rx(f, n + IP6_LEN + 32U);
  cl_assert_equal_i(s_num_tx, 1);
  s_num_tx = 0;
}

static int prv_bound4(uint16_t port) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);

  cl_assert(s >= 0);
  cl_assert_equal_i(
      pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = port}), 0);
  return s;
}

void test_net_udp__initialize(void) {
  net_test_setup();
  pbl_net__arp_reset(&s_nif);
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  cl_assert_equal_i(pbl_net__random_init(), 0);
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = s_our_ip;
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
  s_notified = 0;
  s_queue_full = false;
}

void test_net_udp__cleanup(void) {
  pbl_net__arp_reset(&s_nif);
  pbl_net__nd_reset(&s_nif);
  net_test_assert_no_leak();
}

void test_net_udp__bind_rules(void) {
  int a = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  int b = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  int c = pbl_net_socket(PBL_NET_IPV6, PBL_NET_DGRAM);
  struct pbl_net_sockaddr port7 = {.family = PBL_NET_IPV4, .port = 7};

  cl_assert(a >= 0 && b >= 0 && c >= 0);
  cl_assert_equal_i(pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM), -EMFILE);
  cl_assert_equal_i(pbl_net_socket((enum pbl_net_family)9, PBL_NET_DGRAM), -EAFNOSUPPORT);
  cl_assert_equal_i(pbl_net_socket(PBL_NET_IPV4, (enum pbl_net_sock_type)9), -EPROTONOSUPPORT);

  cl_assert_equal_i(pbl_net_bind(a, &port7), 0);
  cl_assert_equal_i(pbl_net_bind(a, &port7), -EINVAL);
  cl_assert_equal_i(pbl_net_bind(b, &port7), -EADDRINUSE);
  cl_assert_equal_i(pbl_net_bind(c, &port7), -EAFNOSUPPORT);
  cl_assert_equal_i(
      pbl_net_bind(
          b, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 8, .ipv4 = s_other_ip}),
      -EADDRNOTAVAIL);
  cl_assert_equal_i(
      pbl_net_bind(b,
                   &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 8, .ipv4 = s_our_ip}),
      0);

  // IPv6 holds its ports apart
  cl_assert_equal_i(pbl_net_bind(c, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .port = 7}),
                    0);

  cl_assert_equal_i(pbl_net_close(a), 0);
  cl_assert_equal_i(pbl_net_close(a), -EBADF);
  cl_assert_equal_i(pbl_net_bind(-1, &port7), -EBADF);
  cl_assert_equal_i(pbl_net_bind(99, &port7), -EBADF);
  a = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  cl_assert_equal_i(pbl_net_bind(a, &port7), 0);
}

void test_net_udp__dynamic_ports(void) {
  int a = prv_bound4(0U);
  int b = prv_bound4(0U);

  cl_assert(pbl_net__socks[a].local.port >= 49152U);
  cl_assert(pbl_net__socks[b].local.port >= 49152U);
  cl_assert(pbl_net__socks[a].local.port != pbl_net__socks[b].local.port);
}

void test_net_udp__datagram_received(void) {
  int s = prv_bound4(7U);
  struct pbl_net_sockaddr from;
  uint8_t f[128], buf[32];

  cl_assert_equal_i(pbl_net_set_notify(s, (struct pbl_msgq *)1, &s_notify_msg), 0);

  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "hello", 5U, false));
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5001U, 7U, "again", 5U, false));
  cl_assert_equal_i(s_num_tx, 0);
  // Once, as datagrams start waiting
  cl_assert_equal_i(s_notified, 1);

  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), 5);
  cl_assert(memcmp(buf, "hello", 5) == 0);
  cl_assert_equal_i(from.family, PBL_NET_IPV4);
  cl_assert_equal_i(from.port, 5000U);
  cl_assert(memcmp(from.ipv4.b, s_peer_ip.b, 4) == 0);
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), 5);
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), -EAGAIN);

  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "", 0U, false));
  cl_assert_equal_i(s_notified, 2);
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), 0);
}

void test_net_udp__notify_posts_for_datagrams_already_waiting(void) {
  int s = prv_bound4(7U);
  uint8_t f[128], buf[32];

  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "early", 5U, false));
  cl_assert_equal_i(pbl_net_set_notify(s, (struct pbl_msgq *)1, &s_notify_msg), 0);
  cl_assert_equal_i(s_notified, 1);

  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "late", 4U, false));
  cl_assert_equal_i(s_notified, 1);
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), 5);
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), 4);
}

void test_net_udp__notify_missed_on_a_full_queue_posts_again(void) {
  int s = prv_bound4(7U);
  uint8_t f[128];

  cl_assert_equal_i(pbl_net_set_notify(s, (struct pbl_msgq *)1, &s_notify_msg), 0);

  s_queue_full = true;
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "lost", 4U, false));
  cl_assert_equal_i(s_notified, 0);

  s_queue_full = false;
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "again", 5U, false));
  cl_assert_equal_i(s_notified, 1);
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "more", 4U, false));
  cl_assert_equal_i(s_notified, 1);
}

void test_net_udp__broadcast_and_no_checksum_taken(void) {
  int s = prv_bound4(7U);
  uint8_t f[128], buf[32];

  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_bcast_ip, 5000U, 7U, "bcast", 5U, false));
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "nosum", 5U, true));

  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), 5);
  cl_assert(memcmp(buf, "bcast", 5) == 0);
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), 5);
  cl_assert(memcmp(buf, "nosum", 5) == 0);
}

void test_net_udp__malformed_dropped(void) {
  int s = prv_bound4(7U);
  uint8_t f[128], buf[32];
  size_t n;

  // A length that is not the IP payload's, short or long
  n = prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "hello", 5U, false);
  pbl_put_be16(UDP_LEN + 4U, &f[ETH_LEN + IP4_LEN + 4]);
  net_test_rx(f, n);
  pbl_put_be16(UDP_LEN + 6U, &f[ETH_LEN + IP4_LEN + 4]);
  net_test_rx(f, n);

  // A wrong checksum
  n = prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "hello", 5U, false);
  f[n - 1] ^= 0x01U;
  net_test_rx(f, n);

  // Shorter than the header
  n = prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "", 0U, false);
  pbl_put_be16(IP4_LEN + 4U, &f[ETH_LEN + 2]);
  pbl_put_be16(0U, &f[ETH_LEN + 10]);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &f[ETH_LEN], IP4_LEN)),
               &f[ETH_LEN + 10]);
  net_test_rx(f, ETH_LEN + IP4_LEN + 4U);

  // To port 0
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 0U, "hello", 5U, false));

  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), -EAGAIN);
  cl_assert_equal_i(s_num_tx, 0);
}

void test_net_udp__port_unreachable(void) {
  uint8_t f[128];
  const uint8_t *ip = &s_tx[0][ETH_LEN];
  const uint8_t *icmp = &ip[IP4_LEN];
  size_t n;

  prv_learn_peer4();
  n = prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 9U, "hello", 5U, false);
  net_test_rx(f, n);

  cl_assert_equal_i(s_num_tx, 1);
  cl_assert_equal_i(ip[9], PBL_NET__IP_PROTO_ICMP);
  cl_assert(memcmp(&ip[16], s_peer_ip.b, 4) == 0);
  cl_assert_equal_i(icmp[0], ICMP_UNREACH);
  cl_assert_equal_i(icmp[1], PBL_NET__ICMP_UNREACH_PORT);
  cl_assert_equal_i(
      pbl_net__cksum_finish(pbl_net__cksum_add(0U, icmp, s_tx_len[0] - ETH_LEN - IP4_LEN)), 0);
  // The whole datagram, quoted from its IP header
  cl_assert_equal_i(s_tx_len[0], ETH_LEN + IP4_LEN + 8U + (n - ETH_LEN));
  cl_assert(memcmp(&icmp[8], &f[ETH_LEN], n - ETH_LEN) == 0);

  // Never for broadcasts
  s_num_tx = 0;
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_bcast_ip, 5000U, 9U, "hello", 5U, false));
  cl_assert_equal_i(s_num_tx, 0);
}

void test_net_udp__connected_takes_its_peer_only(void) {
  int s = prv_bound4(7U);
  uint8_t f[128], buf[32];

  prv_learn_peer4();
  cl_assert_equal_i(
      pbl_net_connect(
          s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 5000U, .ipv4 = s_peer_ip},
          PBL_NO_WAIT),
      0);

  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5001U, 7U, "other", 5U, false));
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), -EAGAIN);
  // As to a port nobody holds
  cl_assert_equal_i(s_num_tx, 1);

  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "peer", 4U, false));
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), 4);

  s_num_tx = 0;
  cl_assert_equal_i(pbl_net_sendto(s, "x", 1U, nullptr), 1);
  cl_assert_equal_i(s_num_tx, 1);
  cl_assert_equal_i(pbl_get_be16(&s_tx[0][ETH_LEN + IP4_LEN + 2]), 5000U);
}

void test_net_udp__full_buffer_drops(void) {
  int s = prv_bound4(7U);
  uint8_t f[1600], buf[1500];
  int n = 0;

  memset(buf, 0xA5, sizeof(buf));
  for (int i = 0; i < 4; i++) {
    net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, buf, 900U, false));
  }
  cl_assert(pbl_net__socks[s].rx_dropped > 0U);

  while (pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT) == 900) {
    n++;
  }
  cl_assert_equal_i(n, 2);

  // A datagram larger than the buffer given is dropped
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, buf, 100U, false));
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, buf, 10U, false));
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, 50U, nullptr, PBL_NO_WAIT), -EMSGSIZE);
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, 50U, nullptr, PBL_NO_WAIT), 10);
}

void test_net_udp__sent(void) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  const struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = 9000U, .ipv4 = s_peer_ip};
  const uint8_t *ip = &s_tx[0][ETH_LEN];
  const uint8_t *udp = &ip[IP4_LEN];
  uint8_t big[1473] = {0};

  prv_learn_peer4();
  cl_assert_equal_i(pbl_net_sendto(s, "hello", 5U, nullptr), -EDESTADDRREQ);
  cl_assert_equal_i(pbl_net_sendto(s, "hello", 5U, &to), 5);

  cl_assert_equal_i(s_num_tx, 1);
  cl_assert_equal_i(s_tx_flags[0], 0U);
  cl_assert_equal_i(ip[9], PBL_NET__IP_PROTO_UDP);
  // Bound on the way
  cl_assert(pbl_get_be16(&udp[0]) >= 49152U);
  cl_assert_equal_i(pbl_get_be16(&udp[0]), pbl_net__socks[s].local.port);
  cl_assert_equal_i(pbl_get_be16(&udp[2]), 9000U);
  cl_assert_equal_i(pbl_get_be16(&udp[4]), UDP_LEN + 5U);
  cl_assert(memcmp(&udp[UDP_LEN], "hello", 5) == 0);
  cl_assert_equal_i(prv_udp4_cksum(&s_our_ip, &s_peer_ip, udp, UDP_LEN + 5U), 0);

  // The largest datagram that is not fragmented
  cl_assert_equal_i(pbl_net_sendto(s, big, sizeof(big), &to), -EMSGSIZE);
  cl_assert_equal_i(pbl_net_sendto(s, big, sizeof(big) - 1U, &to), (int)sizeof(big) - 1);

  cl_assert_equal_i(pbl_net_sendto(s, "x", 1U,
                                   &(struct pbl_net_sockaddr){
                                     .family = PBL_NET_IPV4,
                                     .port = 9000U,
                                     .ipv4 = {{224, 0, 0, 1}}
                                   }),
                    -EINVAL);
  cl_assert_equal_i(
      pbl_net_sendto(s, "x", 1U, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 9}),
      -EINVAL);
  cl_assert_equal_i(
      pbl_net_sendto(s, "x", 1U, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .port = 9}),
      -EAFNOSUPPORT);

  s_nif.link_up = false;
  cl_assert_equal_i(pbl_net_sendto(s, "x", 1U, &to), -ENETDOWN);
}

void test_net_udp__sent_offloaded(void) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  const struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = 9000U, .ipv4 = s_peer_ip};

  s_nif.tx_csum = true;
  prv_learn_peer4();
  cl_assert_equal_i(pbl_net_sendto(s, "hello", 5U, &to), 5);

  cl_assert_equal_i(s_num_tx, 1);
  cl_assert(s_tx_flags[0] & PBL_NET__BUF_TX_CSUM);
  cl_assert_equal_i(pbl_get_be16(&s_tx[0][ETH_LEN + IP4_LEN + 6]), 0U);
}

void test_net_udp__ipv6(void) {
  int s = pbl_net_socket(PBL_NET_IPV6, PBL_NET_DGRAM);
  const struct pbl_net_sockaddr to = {.family = PBL_NET_IPV6, .port = 9000U, .ipv6 = s_peer_ll};
  struct pbl_net_sockaddr from;
  struct pbl_net_ipv6_addr src, dst;
  uint8_t f[128], buf[32];
  const uint8_t *ip = &s_tx[0][ETH_LEN];
  size_t n;

  prv_ready6();
  cl_assert_equal_i(pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .port = 7}),
                    0);

  net_test_rx(f, prv_udp6(f, s_our_mac, &s_peer_ll, &s_ll, 7U, "hello", 5U, false));
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), 5);
  cl_assert_equal_i(from.family, PBL_NET_IPV6);
  cl_assert(pbl_net__ipv6_eq(&from.ipv6, &s_peer_ll));

  // A checksum is a must
  net_test_rx(f, prv_udp6(f, s_our_mac, &s_peer_ll, &s_ll, 7U, "hello", 5U, true));
  cl_assert_equal_i(pbl_net_recvfrom(s, buf, sizeof(buf), nullptr, PBL_NO_WAIT), -EAGAIN);

  // Sent with the link-local source and a right checksum
  cl_assert_equal_i(pbl_net_sendto(s, "hey", 3U, &to), 3);
  cl_assert_equal_i(s_num_tx, 1);
  cl_assert_equal_i(ip[6], PBL_NET__IP_PROTO_UDP);
  memcpy(src.b, &ip[8], 16);
  memcpy(dst.b, &ip[24], 16);
  cl_assert(pbl_net__ipv6_eq(&src, &s_ll));
  cl_assert(pbl_net__ipv6_eq(&dst, &s_peer_ll));
  cl_assert_equal_i(
      pbl_net__ipv6_cksum(&src, &dst, PBL_NET__IP_PROTO_UDP, &ip[IP6_LEN], UDP_LEN + 3U), 0);

  // Port unreachable for our address, not for a group
  s_num_tx = 0;
  n = prv_udp6(f, s_our_mac, &s_peer_ll, &s_ll, 9U, "hello", 5U, false);
  net_test_rx(f, n);
  cl_assert_equal_i(s_num_tx, 1);
  cl_assert_equal_i(ip[IP6_LEN], ICMPV6_UNREACH);
  cl_assert_equal_i(ip[IP6_LEN + 1], PBL_NET__ICMPV6_UNREACH_PORT);
  cl_assert(memcmp(&ip[IP6_LEN + 8], &f[ETH_LEN], n - ETH_LEN) == 0);

  s_num_tx = 0;
  net_test_rx(f, prv_udp6(f, (const uint8_t[6]){0x33, 0x33, 0, 0, 0, 1}, &s_peer_ll, &s_all_nodes,
                          9U, "hello", 5U, false));
  cl_assert_equal_i(s_num_tx, 0);
}

void test_net_udp__poll(void) {
  int s = prv_bound4(7U);
  struct pbl_net_pollfd p = {.fd = s, .events = PBL_NET_POLLIN | PBL_NET_POLLOUT};
  uint8_t f[128], buf[8];

  cl_assert_equal_i(pbl_net_poll(&p, 1U, PBL_NO_WAIT), 1);
  cl_assert_equal_i(p.revents, PBL_NET_POLLOUT);

  p.events = PBL_NET_POLLIN;
  cl_assert_equal_i(pbl_net_poll(&p, 1U, PBL_NO_WAIT), 0);
  net_test_rx(f, prv_udp4(f, &s_peer_ip, &s_our_ip, 5000U, 7U, "hi", 2U, false));
  cl_assert_equal_i(pbl_net_poll(&p, 1U, PBL_NO_WAIT), 1);
  cl_assert_equal_i(p.revents, PBL_NET_POLLIN);
  cl_assert_equal_i(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 2);
  cl_assert_equal_i(pbl_net_poll(&p, 1U, PBL_NO_WAIT), 0);
}

void test_net_udp__no_keepalive(void) {
  static const struct pbl_net_keepalive ka = {.idle_s = 1U, .interval_s = 1U, .count = 1U};

  cl_assert_equal_i(pbl_net_set_keepalive(prv_bound4(7U), &ka), -EOPNOTSUPP);
}

void test_net_udp__path_mtu(void) {
  static const struct pbl_net_ipv4_addr router4 = {{192, 168, 1, 1}};
  static uint8_t big[1500];
  const struct pbl_net_sockaddr to4 = {.family = PBL_NET_IPV4, .port = 9U, .ipv4 = s_peer_ip};
  const struct pbl_net_sockaddr to6 = {.family = PBL_NET_IPV6, .port = 9U, .ipv6 = s_peer_ll};
  int s4 = prv_bound4(7U);
  int s6 = pbl_net_socket(PBL_NET_IPV6, PBL_NET_DGRAM);
  uint8_t f[256], msg[8 + IP6_LEN + UDP_LEN] = {ICMPV6_TOO_BIG};
  uint8_t *ip = &f[ETH_LEN];
  uint8_t *icmp = &ip[IP4_LEN];
  size_t n;

  prv_learn_peer4();
  prv_ready6();

  // IPv4: a router could only forward 1000 bytes of a datagram to the peer
  n = net_test_eth(f, s_our_mac, s_peer_mac, PBL_NET__ETHERTYPE_IPV4);
  memset(ip, 0, IP4_LEN + 8U + IP4_LEN + UDP_LEN);
  ip[0] = 0x45;
  pbl_put_be16(IP4_LEN + 8U + IP4_LEN + UDP_LEN, &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_ICMP;
  memcpy(&ip[12], router4.b, 4);
  memcpy(&ip[16], s_our_ip.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);
  icmp[0] = ICMP_UNREACH;
  icmp[1] = 4U;
  pbl_put_be16(1000U, &icmp[6]);
  icmp[8] = 0x45;
  icmp[8 + 9] = PBL_NET__IP_PROTO_UDP;
  memcpy(&icmp[8 + 16], s_peer_ip.b, 4);

  // Not believed for a packet that was not ours
  memcpy(&icmp[8 + 12], s_other_ip.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, icmp, 8U + IP4_LEN + UDP_LEN)),
               &icmp[2]);
  net_test_rx(f, n + IP4_LEN + 8U + IP4_LEN + UDP_LEN);
  cl_assert_equal_i(s_nif.stats.pmtu_updates, 0U);

  memcpy(&icmp[8 + 12], s_our_ip.b, 4);
  pbl_put_be16(0U, &icmp[2]);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, icmp, 8U + IP4_LEN + UDP_LEN)),
               &icmp[2]);
  net_test_rx(f, n + IP4_LEN + 8U + IP4_LEN + UDP_LEN);

  cl_assert_equal_i(pbl_net_sendto(s4, big, 1000U - IP4_LEN - UDP_LEN + 1U, &to4), -EMSGSIZE);
  cl_assert_equal_i(pbl_net_sendto(s4, big, 1000U - IP4_LEN - UDP_LEN, &to4),
                    (int)(1000U - IP4_LEN - UDP_LEN));

  // IPv6: below the minimum MTU, which the path is then taken to be
  cl_assert(s6 >= 0);
  cl_assert_equal_i(pbl_net_bind(s6, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .port = 7}),
                    0);
  cl_assert_equal_i(pbl_net_sendto(s6, big, 1400U, &to6), 1400);
  pbl_put_be32(1000U, &msg[4]);
  pbl_put_be32(0x60000000U, &msg[8]);
  msg[8 + 6] = PBL_NET__IP_PROTO_UDP;
  memcpy(&msg[8 + 8], s_ll.b, 16);
  memcpy(&msg[8 + 24], s_peer_ll.b, 16);
  pbl_put_be16(pbl_net__ipv6_cksum(&s_peer_ll, &s_ll, PBL_NET__IP_PROTO_ICMPV6, msg, sizeof(msg)),
               &msg[2]);
  n = net_test_eth(f, s_our_mac, s_peer_mac, PBL_NET__ETHERTYPE_IPV6);
  pbl_put_be32(0x60000000U, &f[n]);
  pbl_put_be16(sizeof(msg), &f[n + 4]);
  f[n + 6] = PBL_NET__IP_PROTO_ICMPV6;
  f[n + 7] = 64U;
  memcpy(&f[n + 8], s_peer_ll.b, 16);
  memcpy(&f[n + 24], s_ll.b, 16);
  memcpy(&f[n + IP6_LEN], msg, sizeof(msg));
  net_test_rx(f, n + IP6_LEN + sizeof(msg));

  cl_assert_equal_i(pbl_net_sendto(s6, big, 1400U, &to6), -EMSGSIZE);
  cl_assert_equal_i(pbl_net_sendto(s6, big, 1280U - IP6_LEN - UDP_LEN, &to6),
                    (int)(1280U - IP6_LEN - UDP_LEN));
  cl_assert_equal_i(s_nif.stats.pmtu_updates, 2U);

  // The IPv4 one was not taken for IPv6, nor the other way
  cl_assert_equal_i(
      pbl_net__pmtu(&s_nif, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .ipv6 = s_ll}),
      1500U);
}
