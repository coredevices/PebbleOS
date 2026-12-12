/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/socket.h>

static const struct pbl_net_ipv4_addr s_our_ip = {{192, 168, 1, 10}};
static const struct pbl_net_ipv4_addr s_peer_ip = {{192, 168, 1, 20}};
static const struct pbl_net_ipv4_addr s_lo_ip = {{127, 0, 0, 1}};
static const struct pbl_net_ipv6_addr s_lo_ip6 = {{[15] = 1}};

static struct pbl_net__if *s_lo;
static int s_kicks;

int pbl_msgq_put(struct pbl_msgq *q, const void *msg, pbl_timeout_t timeout) {
  return 0;
}

void pbl_net__lo_kick(void) {
  s_kicks++;
}

// The network thread, until nothing waits on the loopback interface
static void prv_run(void) {
  while (s_kicks != 0) {
    s_kicks = 0;
    pbl_net__lo_poll(s_lo);
    (void)pbl_net__tcp_tick();
  }
}

static struct pbl_net_sockaddr prv_addr4(const struct pbl_net_ipv4_addr *addr, uint16_t port) {
  return (struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = port, .ipv4 = *addr};
}

PBL_TEST_SETUP(net_loopback) {
  net_test_setup();
  s_lo = pbl_net__lo_add();
  pbl_test_assert(s_lo != nullptr);
  s_kicks = 0;
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_test_assert_eq(pbl_net__random_init(), 0);
  pbl_net__ipv4_set_addr(&s_nif, &s_our_ip, &(struct pbl_net_ipv4_addr){{255, 255, 255, 0}},
                         nullptr);
  s_num_tx = 0;
}

PBL_TEST_TEARDOWN(net_loopback) {
  prv_run();
  pbl_net__arp_reset(&s_nif);
  pbl_net__nd_reset(&s_nif);
  // Nothing went out of the device
  pbl_test_assert_eq(s_num_tx, 0);
  net_test_assert_no_leak();
}

PBL_TEST(net_loopback, interface) {
  pbl_test_assert_eq(s_lo->index, 2);
  pbl_test_assert_str_eq(s_lo->name, "lo");
  pbl_test_assert(s_lo->link_up);
  pbl_test_assert(pbl_net__if_loopback() == s_lo);
  pbl_test_assert(pbl_net__ipv4_owner(&s_lo_ip) == s_lo);
  pbl_test_assert(pbl_net__ipv6_owner(&s_lo_ip6, 0U) == s_lo);

  // To an address of the stack by it, to others not
  pbl_test_assert(pbl_net__ipv4_route(&s_lo_ip) == s_lo);
  pbl_test_assert(pbl_net__ipv4_route(&s_our_ip) == s_lo);
  pbl_test_assert(pbl_net__ipv4_route(&s_peer_ip) == &s_nif);
  pbl_test_assert(pbl_net__ipv4_route(&(struct pbl_net_ipv4_addr){{127, 0, 0, 2}}) == s_lo);
  pbl_test_assert(pbl_net__ipv4_route(&(struct pbl_net_ipv4_addr){{8, 8, 8, 8}}) == &s_nif);
  pbl_test_assert(pbl_net__ipv6_route(&s_lo_ip6, 0U) == s_lo);
}

static void prv_udp_round_trip(const struct pbl_net_sockaddr *to) {
  int server = pbl_net_socket((enum pbl_net_family)to->family, PBL_NET_DGRAM);
  int client = pbl_net_socket((enum pbl_net_family)to->family, PBL_NET_DGRAM);
  struct pbl_net_sockaddr any = {.family = to->family, .port = to->port};
  struct pbl_net_sockaddr from;
  uint8_t buf[16];

  pbl_test_assert_eq(pbl_net_bind(server, &any), 0);
  pbl_test_assert_eq(pbl_net_sendto(client, "ping", 4U, to), 4);
  // Not before the network thread runs
  pbl_test_assert_eq(pbl_net_recvfrom(server, buf, sizeof(buf), &from, PBL_NO_WAIT), -EAGAIN);
  prv_run();
  pbl_test_assert_eq(pbl_net_recvfrom(server, buf, sizeof(buf), &from, PBL_NO_WAIT), 4);
  pbl_test_assert_mem_eq(buf, "ping", 4);
  pbl_test_assert_eq(from.scope, s_lo->index);
  // From the address it was sent to
  if (to->family == PBL_NET_IPV4) {
    pbl_test_assert_mem_eq(from.ipv4.b, to->ipv4.b, 4);
  } else {
    pbl_test_assert_mem_eq(from.ipv6.b, to->ipv6.b, 16);
  }

  pbl_test_assert_eq(pbl_net_sendto(server, "pong!", 5U, &from), 5);
  prv_run();
  pbl_test_assert_eq(pbl_net_recvfrom(client, buf, sizeof(buf), &from, PBL_NO_WAIT), 5);
  pbl_test_assert_mem_eq(buf, "pong!", 5);
  pbl_test_assert_eq(from.port, to->port);

  pbl_test_assert_eq(pbl_net_close(server), 0);
  pbl_test_assert_eq(pbl_net_close(client), 0);
}

PBL_TEST(net_loopback, udp_ipv4) {
  struct pbl_net_sockaddr to = prv_addr4(&s_lo_ip, 7U);

  prv_udp_round_trip(&to);
}

PBL_TEST(net_loopback, udp_to_own_address) {
  struct pbl_net_sockaddr to = prv_addr4(&s_our_ip, 7U);

  prv_udp_round_trip(&to);
}

PBL_TEST(net_loopback, udp_whole_network) {
  struct pbl_net_sockaddr to = prv_addr4(&(struct pbl_net_ipv4_addr){{127, 0, 0, 2}}, 7U);

  prv_udp_round_trip(&to);
}

PBL_TEST(net_loopback, udp_from_a_bound_address) {
  int server = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  int client = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr local = prv_addr4(&s_lo_ip, 5000U);
  struct pbl_net_sockaddr any = {.family = PBL_NET_IPV4, .port = 7U};
  struct pbl_net_sockaddr to = prv_addr4(&s_our_ip, 7U);
  struct pbl_net_sockaddr from;
  uint8_t buf[8];

  pbl_test_assert_eq(pbl_net_bind(server, &any), 0);
  pbl_test_assert_eq(pbl_net_bind(client, &local), 0);

  // From the address it is bound to, where the answer finds it
  pbl_test_assert_eq(pbl_net_sendto(client, "ping", 4U, &to), 4);
  prv_run();
  pbl_test_assert_eq(pbl_net_recvfrom(server, buf, sizeof(buf), &from, PBL_NO_WAIT), 4);
  pbl_test_assert_mem_eq(from.ipv4.b, s_lo_ip.b, 4);
  pbl_test_assert_eq(pbl_net_sendto(server, "pong", 4U, &from), 4);
  prv_run();
  pbl_test_assert_eq(pbl_net_recvfrom(client, buf, sizeof(buf), &from, PBL_NO_WAIT), 4);

  // Not out of the device from it
  to = prv_addr4(&s_peer_ip, 7U);
  pbl_test_assert_eq(pbl_net_sendto(client, "ping", 4U, &to), -EADDRNOTAVAIL);
}

PBL_TEST(net_loopback, not_by_another_interface) {
  int u = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  int u6 = pbl_net_socket(PBL_NET_IPV6, PBL_NET_DGRAM);
  int t = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  struct pbl_net_sockaddr to = prv_addr4(&s_lo_ip, 7U);
  struct pbl_net_sockaddr to6 = {.family = PBL_NET_IPV6, .port = 7U, .ipv6 = s_lo_ip6};

  pbl_test_assert_eq(pbl_net_bind_to_if(u, s_nif.index), 0);
  pbl_test_assert_eq(pbl_net_bind_to_if(u6, s_nif.index), 0);
  pbl_test_assert_eq(pbl_net_bind_to_if(t, s_nif.index), 0);
  pbl_test_assert_eq(pbl_net_sendto(u, "x", 1U, &to), -EINVAL);
  pbl_test_assert_eq(pbl_net_sendto(u6, "x", 1U, &to6), -EINVAL);
  pbl_test_assert_eq(pbl_net_connect(t, &to, PBL_NO_WAIT), -EINVAL);
}

PBL_TEST(net_loopback, udp_ipv6) {
  struct pbl_net_sockaddr to = {.family = PBL_NET_IPV6, .port = 7U, .ipv6 = s_lo_ip6};

  prv_udp_round_trip(&to);
}

PBL_TEST(net_loopback, udp_no_listener) {
  int client = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr to = prv_addr4(&s_lo_ip, 9U);
  uint8_t buf[4];

  pbl_test_assert_eq(pbl_net_connect(client, &to, PBL_NO_WAIT), 0);
  pbl_test_assert_eq(pbl_net_send(client, "x", 1U, PBL_NO_WAIT), 1);
  prv_run();
  // The port unreachable comes back by the loopback interface too, and nothing more
  pbl_test_assert_eq(pbl_net_recv(client, buf, sizeof(buf), PBL_NO_WAIT), -EAGAIN);
}

static void prv_tcp_round_trip(const struct pbl_net_ipv4_addr *addr) {
  int l = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  int c = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  struct pbl_net_sockaddr to = prv_addr4(addr, 80U);
  struct pbl_net_sockaddr any = {.family = PBL_NET_IPV4, .port = 80U};
  struct pbl_net_sockaddr peer;
  uint8_t buf[16];
  int s;

  pbl_test_assert_eq(pbl_net_bind(l, &any), 0);
  pbl_test_assert_eq(pbl_net_listen(l, 1), 0);
  pbl_test_assert_eq(pbl_net_connect(c, &to, PBL_NO_WAIT), -EINPROGRESS);
  prv_run();
  s = pbl_net_accept(l, &peer, PBL_NO_WAIT);
  pbl_test_assert(s >= 0);
  pbl_test_assert_mem_eq(peer.ipv4.b, addr->b, 4);

  pbl_test_assert_eq(pbl_net_send(c, "request", 7U, PBL_NO_WAIT), 7);
  prv_run();
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 7);
  pbl_test_assert_mem_eq(buf, "request", 7);
  pbl_test_assert_eq(pbl_net_send(s, "answer", 6U, PBL_NO_WAIT), 6);
  prv_run();
  pbl_test_assert_eq(pbl_net_recv(c, buf, sizeof(buf), PBL_NO_WAIT), 6);
  pbl_test_assert_mem_eq(buf, "answer", 6);

  pbl_test_assert_eq(pbl_net_close(c), 0);
  prv_run();
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 0);
  pbl_test_assert_eq(pbl_net_close(s), 0);
  pbl_test_assert_eq(pbl_net_close(l), 0);
  prv_run();
}

PBL_TEST(net_loopback, tcp) {
  prv_tcp_round_trip(&s_lo_ip);
}

PBL_TEST(net_loopback, tcp_to_own_address) {
  prv_tcp_round_trip(&s_our_ip);
}

PBL_TEST(net_loopback, tcp_refused) {
  int c = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  struct pbl_net_sockaddr to = prv_addr4(&s_lo_ip, 81U);
  uint8_t buf[4];

  pbl_test_assert_eq(pbl_net_connect(c, &to, PBL_NO_WAIT), -EINPROGRESS);
  prv_run();
  pbl_test_assert_eq(pbl_net_recv(c, buf, sizeof(buf), PBL_NO_WAIT), -ECONNREFUSED);
}

PBL_TEST(net_loopback, not_from_the_link) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  struct pbl_net_sockaddr any = {.family = PBL_NET_IPV4, .port = 7U};
  struct pbl_net_sockaddr from;
  uint8_t f[64], buf[4];
  size_t n = net_test_eth(f, s_our_mac, s_peer_mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];

  pbl_test_assert_eq(pbl_net_bind(s, &any), 0);

  // For the loopback address, from a host on the link
  memset(ip, 0, 29U);
  ip[0] = 0x45;
  pbl_put_be16(29U, &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_UDP;
  memcpy(&ip[12], s_peer_ip.b, 4);
  memcpy(&ip[16], s_lo_ip.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, 20U)), &ip[10]);
  pbl_put_be16(5000U, &ip[20]);
  pbl_put_be16(7U, &ip[22]);
  pbl_put_be16(9U, &ip[24]);
  net_test_rx(f, n + 29U);

  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), -EAGAIN);
  pbl_test_assert_eq(s_num_tx, 0);
}
