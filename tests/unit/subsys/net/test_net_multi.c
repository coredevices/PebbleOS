/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/net.h>
#include <pbl/net/socket.h>

#define ETH_LEN 14U
#define IP4_LEN 20U
#define IP6_LEN 40U
#define UDP_LEN 8U
#define TCP_LEN 20U

#define SYN 0x02U
#define RST 0x04U

// Two interfaces, each on a network of its own
static const uint8_t s_mac2[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x11};
static const struct pbl_net_ipv4_addr s_ip1 = {{192, 168, 1, 10}};
static const struct pbl_net_ipv4_addr s_ip2 = {{10, 0, 0, 10}};
static const struct pbl_net_ipv4_addr s_peer1 = {{192, 168, 1, 20}};
static const struct pbl_net_ipv4_addr s_peer2 = {{10, 0, 0, 20}};
static const struct pbl_net_ipv4_addr s_gw1 = {{192, 168, 1, 1}};
static const struct pbl_net_ipv4_addr s_gw2 = {{10, 0, 0, 1}};
static const struct pbl_net_ipv4_addr s_mask24 = {{255, 255, 255, 0}};
static const struct pbl_net_ipv4_addr s_remote = {{203, 0, 113, 9}};
static const struct pbl_net_ipv6_addr s_peer_ll = {
  {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02}
};

static struct pbl_net__if *s_nif2;

int pbl_msgq_put(struct pbl_msgq *q, const void *msg, pbl_timeout_t timeout) {
  return 0;
}

static struct pbl_net_sockaddr prv_to4(const struct pbl_net_ipv4_addr *addr, uint8_t scope) {
  return (
      struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .scope = scope, .port = 9U, .ipv4 = *addr};
}

// The interface the one frame sent went by, an ARP request for @p target
static uint8_t prv_asked_for(const struct pbl_net_ipv4_addr *target) {
  uint8_t ifindex;

  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_ARP);
  pbl_test_assert_mem_eq(&s_tx[0][ETH_LEN + 24U], target->b, 4);
  ifindex = s_tx_if[0];
  s_num_tx = 0;

  return ifindex;
}

// Where a datagram from a socket goes: by the interface that asks for the next hop
static uint8_t prv_sent_by(int s, const struct pbl_net_ipv4_addr *dst,
                           const struct pbl_net_ipv4_addr *hop) {
  struct pbl_net_sockaddr to = prv_to4(dst, 0U);

  // Nothing resolved or asked for yet
  PBL_NET__IF_FOREACH(nif) {
    pbl_net__arp_reset(nif);
  }
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), 1);

  return prv_asked_for(hop);
}

static size_t prv_udp4(uint8_t *f, const uint8_t *eth_dst, const struct pbl_net_ipv4_addr *src,
                       const struct pbl_net_ipv4_addr *dst, uint16_t dport) {
  size_t n = net_test_eth(f, eth_dst, s_peer_mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];
  uint8_t *udp = &ip[IP4_LEN];

  memset(ip, 0, IP4_LEN + UDP_LEN);
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(IP4_LEN + UDP_LEN + 1U), &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_UDP;
  memcpy(&ip[12], src->b, 4);
  memcpy(&ip[16], dst->b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);
  pbl_put_be16(5000U, &udp[0]);
  pbl_put_be16(dport, &udp[2]);
  pbl_put_be16((uint16_t)(UDP_LEN + 1U), &udp[4]);
  udp[UDP_LEN] = 'y';

  return n + IP4_LEN + UDP_LEN + 1U;
}

static size_t prv_syn4(uint8_t *f, const uint8_t *eth_dst, const struct pbl_net_ipv4_addr *src,
                       const struct pbl_net_ipv4_addr *dst, uint16_t dport) {
  size_t n = net_test_eth(f, eth_dst, s_peer_mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];
  uint8_t *tcp = &ip[IP4_LEN];

  memset(ip, 0, IP4_LEN + TCP_LEN);
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(IP4_LEN + TCP_LEN), &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_TCP;
  memcpy(&ip[12], src->b, 4);
  memcpy(&ip[16], dst->b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);
  pbl_put_be16(5000U, &tcp[0]);
  pbl_put_be16(dport, &tcp[2]);
  pbl_put_be32(1000U, &tcp[4]);
  tcp[12] = 0x50;
  tcp[13] = SYN;
  pbl_put_be16(4096U, &tcp[14]);
  pbl_put_be16(pbl_net__ipv4_cksum(src, dst, PBL_NET__IP_PROTO_TCP, tcp, TCP_LEN), &tcp[16]);

  return n + IP4_LEN + TCP_LEN;
}

// The peer of @p nif resolved, through an ARP request of its own for the interface
static void prv_learn(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *peer) {
  uint8_t f[64];
  size_t n = net_test_eth(f, s_bcast_mac, s_peer_mac, PBL_NET__ETHERTYPE_ARP);
  uint8_t *p = &f[n];

  pbl_put_be16(1U, &p[0]);
  pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &p[2]);
  p[4] = 6U;
  p[5] = 4U;
  pbl_put_be16(1U, &p[6]);
  memcpy(&p[8], s_peer_mac, 6);
  memcpy(&p[14], peer->b, 4);
  memset(&p[18], 0, 6);
  memcpy(&p[24], nif->ipv4_addr.b, 4);
  net_test_rx_on(nif, f, n + 28U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(s_tx_if[0], nif->index);
  s_num_tx = 0;
}

static uint8_t prv_tcp_flags(int i) {
  return s_tx[i][ETH_LEN + IP4_LEN + 13U];
}

PBL_TEST_SETUP(net_multi) {
  net_test_setup();
  s_nif2 = pbl_net__if_add(&s_capture_ops, nullptr, s_mac2, 1500U);
  pbl_test_assert(s_nif2 != nullptr);
  s_nif2->link_up = true;
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_test_assert_eq(pbl_net__random_init(), 0);
  pbl_net__ipv4_set_addr(&s_nif, &s_ip1, &s_mask24, nullptr);
  pbl_net__ipv4_set_addr(s_nif2, &s_ip2, &s_mask24, nullptr);
  s_num_tx = 0;
}

PBL_TEST_TEARDOWN(net_multi) {
  PBL_NET__IF_FOREACH(nif) {
    pbl_net__arp_reset(nif);
    pbl_net__nd_reset(nif);
  }
  net_test_assert_no_leak();
}

PBL_TEST(net_multi, interfaces) {
  pbl_test_assert_eq(s_nif.index, 1);
  pbl_test_assert_eq(s_nif2->index, 2);
  pbl_test_assert(pbl_net__if_get(1U) == &s_nif);
  pbl_test_assert(pbl_net__if_get(2U) == s_nif2);
  pbl_test_assert(pbl_net__if_get(0U) == nullptr);
  pbl_test_assert(pbl_net__if_get(3U) == nullptr);
  // No room for one more
  pbl_test_assert(pbl_net__if_add(&s_capture_ops, nullptr, s_mac2, 1500U) == nullptr);
  pbl_test_assert(pbl_net__ipv4_owner(&s_ip1) == &s_nif);
  pbl_test_assert(pbl_net__ipv4_owner(&s_ip2) == s_nif2);
  pbl_test_assert(pbl_net__ipv4_owner(&s_peer1) == nullptr);
}

PBL_TEST(net_multi, route_by_network) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);

  pbl_test_assert_eq(prv_sent_by(s, &s_peer1, &s_peer1), 1);
  pbl_test_assert_eq(prv_sent_by(s, &s_peer2, &s_peer2), 2);
}

PBL_TEST(net_multi, longest_prefix) {
  static const struct pbl_net_ipv4_addr mask8 = {{255, 0, 0, 0}};
  static const struct pbl_net_ipv4_addr ip1 = {{10, 9, 9, 9}};
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);

  // 10/8 on the first, 10.0.0/24 on the second
  pbl_net__ipv4_set_addr(&s_nif, &ip1, &mask8, nullptr);
  s_num_tx = 0;
  pbl_test_assert_eq(prv_sent_by(s, &s_peer2, &s_peer2), 2);
  pbl_test_assert_eq(prv_sent_by(s, &(struct pbl_net_ipv4_addr){{10, 1, 2, 3}},
                                 &(struct pbl_net_ipv4_addr){{10, 1, 2, 3}}),
                     1);
}

PBL_TEST(net_multi, gateway_by_metric) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);

  // No gateway: nowhere to go
  pbl_test_assert_eq(
      pbl_net_sendto(
          s, "x", 1U,
          &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 9U, .ipv4 = s_remote}),
      -ENETUNREACH);

  pbl_net__ipv4_set_addr(s_nif2, &s_ip2, &s_mask24, &s_gw2);
  s_num_tx = 0;
  pbl_test_assert_eq(prv_sent_by(s, &s_remote, &s_gw2), 2);

  // Equal metrics: the first
  pbl_net__ipv4_set_addr(&s_nif, &s_ip1, &s_mask24, &s_gw1);
  s_num_tx = 0;
  pbl_test_assert_eq(prv_sent_by(s, &s_remote, &s_gw1), 1);

  s_nif.metric = 200U;
  pbl_test_assert_eq(prv_sent_by(s, &s_remote, &s_gw2), 2);
  s_nif2->metric = 300U;
  pbl_test_assert_eq(prv_sent_by(s, &s_remote, &s_gw1), 1);

  // A link that is up before a better metric
  s_nif.link_up = false;
  pbl_test_assert_eq(prv_sent_by(s, &s_remote, &s_gw2), 2);
  s_nif.link_up = true;
}

PBL_TEST(net_multi, link_down) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr to = prv_to4(&s_peer2, 0U);

  s_nif2->link_up = false;
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), -ENETDOWN);
  pbl_test_assert_eq(s_num_tx, 0);
  s_nif2->link_up = true;
}

PBL_TEST(net_multi, scope_of_a_destination) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr to = prv_to4(&s_peer1, 2U);

  // On the first network, by the second interface as told: it has no way there
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), -ENETUNREACH);

  pbl_net__ipv4_set_addr(s_nif2, &s_ip2, &s_mask24, &s_gw2);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), 1);
  pbl_test_assert_eq(prv_asked_for(&s_gw2), 2);

  to.scope = 9U;
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), -EADDRNOTAVAIL);
}

PBL_TEST(net_multi, socket_kept_to_an_interface) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr from;
  uint8_t f[128], buf[8];

  pbl_test_assert_eq(pbl_net_bind_to_if(-1, 1), -EBADF);
  pbl_test_assert_eq(pbl_net_bind_to_if(s, 3), -ENODEV);
  pbl_test_assert_eq(pbl_net_bind_to_if(s, -1), -ENODEV);
  pbl_test_assert_eq(pbl_net_bind_to_if(s, 2), 0);
  pbl_test_assert_eq(
      pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 7U}), 0);

  pbl_net__ipv4_set_addr(&s_nif, &s_ip1, &s_mask24, &s_gw1);
  pbl_net__ipv4_set_addr(s_nif2, &s_ip2, &s_mask24, &s_gw2);
  s_nif2->metric = 500U;
  s_num_tx = 0;
  pbl_test_assert_eq(prv_sent_by(s, &s_remote, &s_gw2), 2);

  // What comes on the other interface is not for it
  prv_learn(&s_nif, &s_peer1);
  net_test_rx_on(&s_nif, f, prv_udp4(f, s_our_mac, &s_peer1, &s_ip1, 7U));
  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), -EAGAIN);
  s_num_tx = 0;

  net_test_rx_on(s_nif2, f, prv_udp4(f, s_mac2, &s_peer2, &s_ip2, 7U));
  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(from.scope, 2);

  // Any again
  pbl_test_assert_eq(pbl_net_bind_to_if(s, 0), 0);
  net_test_rx_on(&s_nif, f, prv_udp4(f, s_our_mac, &s_peer1, &s_ip1, 7U));
  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(from.scope, 1);
}

PBL_TEST(net_multi, address_on_its_interface) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr from;
  uint8_t f[128], buf[8];

  pbl_test_assert_eq(
      pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 7U}), 0);

  // For the address of the second interface, on the first: not taken
  net_test_rx_on(&s_nif, f, prv_udp4(f, s_our_mac, &s_peer1, &s_ip2, 7U));
  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), -EAGAIN);
  pbl_test_assert_eq(s_num_tx, 0);

  net_test_rx_on(s_nif2, f, prv_udp4(f, s_mac2, &s_peer2, &s_ip2, 7U));
  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(from.scope, 2);
  pbl_test_assert_mem_eq(from.ipv4.b, s_peer2.b, 4);

  // The answer goes back by where it came
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &from), 1);
  pbl_test_assert_eq(prv_asked_for(&s_peer2), 2);
}

PBL_TEST(net_multi, bound_address_on_its_interface) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  int t = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  struct pbl_net_sockaddr local = prv_to4(&s_ip1, 0U);
  struct pbl_net_sockaddr to = prv_to4(&s_peer2, 0U);

  pbl_test_assert_eq(pbl_net_bind(s, &local), 0);
  pbl_test_assert_eq(pbl_net_bind(t, &local), 0);
  pbl_test_assert_eq(prv_sent_by(s, &s_peer1, &s_peer1), 1);

  // Not from it by the other interface
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), -EADDRNOTAVAIL);
  pbl_test_assert_eq(pbl_net_connect(t, &to, PBL_NO_WAIT), -EADDRNOTAVAIL);
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_multi, group_on_its_interface) {
  static const uint8_t group_mac[6] = {0x01, 0x00, 0x5E, 0x01, 0x02, 0x03};
  static const struct pbl_net_ipv4_addr group = {{239, 1, 2, 3}};
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr g = prv_to4(&group, 2U);
  struct pbl_net_sockaddr from;
  uint8_t f[128], buf[8];

  pbl_test_assert_eq(
      pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 7U}), 0);
  pbl_test_assert_eq(pbl_net_join(s, &g), 0);
  pbl_test_assert(pbl_net__mcast_find(s_nif2, &g) >= 0);
  pbl_test_assert_eq(pbl_net__mcast_find(&s_nif, &g), -ENOENT);
  // Reported by the interface it was joined on
  pbl_test_assert(s_num_tx > 0);
  for (int i = 0; i < s_num_tx; i++) {
    pbl_test_assert_eq(s_tx_if[i], 2);
  }
  s_num_tx = 0;

  // The group is not taken on the other interface
  net_test_rx_on(&s_nif, f, prv_udp4(f, group_mac, &s_peer1, &group, 7U));
  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), -EAGAIN);
  net_test_rx_on(s_nif2, f, prv_udp4(f, group_mac, &s_peer2, &group, 7U));
  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(from.scope, 2);

  g.scope = 1U;
  pbl_test_assert_eq(pbl_net_leave(s, &g), -EADDRNOTAVAIL);
  g.scope = 3U;
  pbl_test_assert_eq(pbl_net_join(s, &g), -ENODEV);

  // Without a scope, on the interface the socket is kept to
  pbl_test_assert_eq(pbl_net_bind_to_if(s, 2), 0);
  g.scope = 0U;
  pbl_test_assert_eq(pbl_net_leave(s, &g), 0);
  pbl_test_assert_eq(pbl_net__mcast_find(s_nif2, &g), -ENOENT);
  pbl_test_assert_eq(pbl_net_close(s), 0);
  s_num_tx = 0;
}

PBL_TEST(net_multi, listener_kept_to_an_interface) {
  int l = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  struct pbl_net_sockaddr from;
  uint8_t f[128];
  int c;

  pbl_test_assert_eq(pbl_net_bind_to_if(l, 2), 0);
  pbl_test_assert_eq(
      pbl_net_bind(l, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 80U}), 0);
  pbl_test_assert_eq(pbl_net_listen(l, 2), 0);
  pbl_test_assert_eq(pbl_net_bind_to_if(l, 1), -EISCONN);

  prv_learn(&s_nif, &s_peer1);
  prv_learn(s_nif2, &s_peer2);

  // Refused on the first interface
  net_test_rx_on(&s_nif, f, prv_syn4(f, s_our_mac, &s_peer1, &s_ip1, 80U));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(s_tx_if[0], 1);
  pbl_test_assert((prv_tcp_flags(0) & RST) != 0U);
  s_num_tx = 0;

  net_test_rx_on(s_nif2, f, prv_syn4(f, s_mac2, &s_peer2, &s_ip2, 80U));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(s_tx_if[0], 2);
  pbl_test_assert_eq(prv_tcp_flags(0) & (SYN | RST), SYN);
  s_num_tx = 0;

  c = pbl_net_accept(l, &from, PBL_NO_WAIT);
  pbl_test_assert(c == -EAGAIN || c >= 0);
  pbl_test_assert_eq(pbl_net_close(l), 0);
  s_num_tx = 0;
}

PBL_TEST(net_multi, link_local_by_scope) {
  int s = pbl_net_socket(PBL_NET_IPV6, PBL_NET_DGRAM);
  struct pbl_net_sockaddr to = {.family = PBL_NET_IPV6, .port = 9U, .ipv6 = s_peer_ll};

  PBL_NET__IF_FOREACH(nif) {
    pbl_net__ipv6_link_up(nif);
  }
  for (int i = 0; i < 3; i++) {
    s_now_ms += 1000U;
    PBL_NET__IF_FOREACH(nif) {
      pbl_net__nd_tick(nif);
      pbl_net__mld_tick(nif);
    }
  }
  s_num_tx = 0;

  pbl_test_assert(memcmp(&s_nif.ipv6_addrs[0].addr, &s_nif2->ipv6_addrs[0].addr, 16) != 0);
  pbl_test_assert(pbl_net__ipv6_owner(&s_nif2->ipv6_addrs[0].addr, 0U) == s_nif2);
  pbl_test_assert(pbl_net__ipv6_owner(&s_nif2->ipv6_addrs[0].addr, 1U) == nullptr);

  // A solicitation for the peer, on the interface told, else on the first
  for (uint8_t scope = 0U; scope <= 2U; scope += 2U) {
    to.scope = scope;
    pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), 1);
    pbl_test_assert_eq(s_num_tx, 1);
    pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_IPV6);
    pbl_test_assert_eq(s_tx_if[0], scope == 0U ? 1 : scope);
    pbl_test_assert_mem_eq(&s_tx[0][6], scope == 2U ? s_mac2 : s_our_mac, 6);
    s_num_tx = 0;
  }
}

PBL_TEST(net_multi, state_of_each_link) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr to = prv_to4(&s_peer1, 0U);

  // The same address resolved on one link is not on the other
  prv_learn(&s_nif, &s_peer1);
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), 1);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_IPV4);
  s_num_tx = 0;

  pbl_net__ipv4_set_addr(s_nif2, &s_ip2, &s_mask24, &s_gw2);
  s_num_tx = 0;
  to.scope = 2U;
  pbl_test_assert_eq(pbl_net_sendto(s, "x", 1U, &to), 1);
  pbl_test_assert_eq(prv_asked_for(&s_gw2), 2);
}
