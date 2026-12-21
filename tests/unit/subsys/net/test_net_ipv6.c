/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/dns.h>

#define ETH_LEN 14U
#define IP6_LEN 40U

#define ECHO_REQUEST 128U
#define ECHO_REPLY   129U
#define MLD_QUERY    130U
#define MLD_REPORT   143U
#define RS           133U
#define RA           134U
#define NS           135U
#define NA           136U

#define NA_R 0x80000000U
#define NA_S 0x40000000U
#define NA_O 0x20000000U

#define PIO_L 0x80U
#define PIO_A 0x40U

static const struct pbl_net_ipv6_addr s_unspec = {0};
static const struct pbl_net_ipv6_addr s_all_nodes = {
  {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01}
};
static const struct pbl_net_ipv6_addr s_peer_ll = {
  {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02}
};
static const struct pbl_net_ipv6_addr s_router_ll = {
  {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFE}
};
static const struct pbl_net_ipv6_addr s_far = {
  {0x20, 0x01, 0x0D, 0xB8, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01}
};
static const uint8_t s_prefix[8] = {0x20, 0x01, 0x0D, 0xB8, 0x00, 0x01, 0x00, 0x00};

static struct pbl_net_ipv6_addr s_ll;

static size_t prv_ip6(uint8_t *f, const uint8_t *eth_dst, const uint8_t *eth_src,
                      const struct pbl_net_ipv6_addr *src, const struct pbl_net_ipv6_addr *dst,
                      uint8_t next, uint8_t hop, const void *payload, size_t len) {
  size_t n = net_test_eth(f, eth_dst, eth_src, PBL_NET__ETHERTYPE_IPV6);
  uint8_t *ip = &f[n];

  pbl_put_be32(0x60000000U, ip);
  pbl_put_be16((uint16_t)len, &ip[4]);
  ip[6] = next;
  ip[7] = hop;
  memcpy(&ip[8], src->b, 16);
  memcpy(&ip[24], dst->b, 16);
  memcpy(&ip[40], payload, len);

  return n + IP6_LEN + len;
}

// An ICMPv6 packet, its checksum filled in
static size_t prv_icmp6(uint8_t *f, const uint8_t *eth_dst, const uint8_t *eth_src,
                        const struct pbl_net_ipv6_addr *src, const struct pbl_net_ipv6_addr *dst,
                        uint8_t hop, uint8_t *msg, size_t len) {
  pbl_put_be16(0U, &msg[2]);
  pbl_put_be16(pbl_net__ipv6_cksum(src, dst, PBL_NET__IP_PROTO_ICMPV6, msg, len), &msg[2]);

  return prv_ip6(f, eth_dst, eth_src, src, dst, PBL_NET__IP_PROTO_ICMPV6, hop, msg, len);
}

static void prv_mcast_mac(const struct pbl_net_ipv6_addr *g, uint8_t mac[6]) {
  mac[0] = 0x33;
  mac[1] = 0x33;
  memcpy(&mac[2], &g->b[12], 4);
}

static size_t prv_echo(uint8_t *msg, size_t payload_len) {
  memset(msg, 0, 8U + payload_len);
  msg[0] = ECHO_REQUEST;
  pbl_put_be16(0x4242U, &msg[4]);
  for (size_t i = 0; i < payload_len; i++) {
    msg[8 + i] = (uint8_t)i;
  }

  return 8U + payload_len;
}

static size_t prv_ns(uint8_t *msg, const struct pbl_net_ipv6_addr *target, const uint8_t *sllao) {
  memset(msg, 0, 32);
  msg[0] = NS;
  memcpy(&msg[8], target->b, 16);
  if (sllao == nullptr) {
    return 24U;
  }
  msg[24] = 1U;
  msg[25] = 1U;
  memcpy(&msg[26], sllao, 6);

  return 32U;
}

static size_t prv_na(uint8_t *msg, const struct pbl_net_ipv6_addr *target, uint32_t flags,
                     const uint8_t *tllao) {
  size_t n = prv_ns(msg, target, tllao);

  msg[0] = NA;
  pbl_put_be32(flags, &msg[4]);
  if (tllao != nullptr) {
    msg[24] = 2U;
  }

  return n;
}

// A router advertisement with the router's link address and a prefix
static size_t prv_ra(uint8_t *msg, uint16_t lifetime_s, const uint8_t prefix[8], uint8_t plen,
                     uint8_t flags, uint32_t valid_s, uint32_t preferred_s) {
  uint8_t *pio = &msg[24];

  memset(msg, 0, 56);
  msg[0] = RA;
  msg[4] = 64U;
  pbl_put_be16(lifetime_s, &msg[6]);
  msg[16] = 1U;
  msg[17] = 1U;
  memcpy(&msg[18], s_gw_mac, 6);

  pio[0] = 3U;
  pio[1] = 4U;
  pio[2] = plen;
  pio[3] = flags;
  pbl_put_be32(valid_s, &pio[4]);
  pbl_put_be32(preferred_s, &pio[8]);
  memcpy(&pio[16], prefix, 8);

  return 56U;
}

static void prv_tick(uint64_t ms) {
  s_now_ms += ms;
  pbl_net__nd_tick(&s_nif);
  pbl_net__mld_tick(&s_nif);
}

// The ICMPv6 message of a frame sent, behind any hop-by-hop header, checked
static const uint8_t *prv_tx_icmp6(int idx, uint8_t type, struct pbl_net_ipv6_addr *src,
                                   struct pbl_net_ipv6_addr *dst) {
  const uint8_t *f = s_tx[idx];
  const uint8_t *ip = &f[ETH_LEN];
  const uint8_t *p = &ip[IP6_LEN];
  size_t len = pbl_get_be16(&ip[4]);

  pbl_test_assert(idx < s_num_tx);
  pbl_test_assert_eq(pbl_get_be16(&f[12]), PBL_NET__ETHERTYPE_IPV6);
  pbl_test_assert_eq(s_tx_len[idx], ETH_LEN + IP6_LEN + len);
  memcpy(src->b, &ip[8], 16);
  memcpy(dst->b, &ip[24], 16);

  if (ip[6] == PBL_NET__IP_PROTO_HOPOPT) {
    pbl_test_assert_eq(p[0], PBL_NET__IP_PROTO_ICMPV6);
    p += 8;
    len -= 8U;
  } else {
    pbl_test_assert_eq(ip[6], PBL_NET__IP_PROTO_ICMPV6);
  }

  pbl_test_assert_eq(pbl_net__ipv6_cksum(src, dst, PBL_NET__IP_PROTO_ICMPV6, p, len), 0);
  pbl_test_assert_eq(p[0], type);

  return p;
}

// The link-local address checked and in use, what was sent for it forgotten
static void prv_ready(void) {
  pbl_net__ipv6_link_up(&s_nif);
  prv_tick(0U);
  prv_tick(1000U);
  pbl_test_assert_eq(s_nif.ipv6_addrs[0].state, PBL_NET__IPV6_ADDR_PREFERRED);
  s_ll = s_nif.ipv6_addrs[0].addr;
  // Past the router solicitations
  prv_tick(4000U);
  prv_tick(4000U);
  s_num_tx = 0;
}

// The peer in the neighbor cache, through a solicitation of its own for us
static void prv_learn_peer(void) {
  uint8_t f[128], msg[32];
  struct pbl_net_ipv6_addr group;

  pbl_net__ipv6_solicited_node(&s_ll, &group);
  uint8_t gmac[6];
  prv_mcast_mac(&group, gmac);
  net_test_rx(f, prv_icmp6(f, gmac, s_peer_mac, &s_peer_ll, &group, 255U, msg,
                           prv_ns(msg, &s_ll, s_peer_mac)));
  pbl_test_assert_eq(s_num_tx, 1);
  s_num_tx = 0;
}

static size_t prv_ping_ll(uint8_t *f, const struct pbl_net_ipv6_addr *dst, size_t payload_len) {
  uint8_t msg[1500];

  return prv_icmp6(f, s_our_mac, s_peer_mac, &s_peer_ll, dst, 64U, msg, prv_echo(msg, payload_len));
}

// The address made from the advertised prefix, checked and in use
static const struct pbl_net__ipv6_ifaddr *prv_global(void) {
  for (size_t i = 0; i < CONFIG_NET_IPV6_ADDRS; i++) {
    const struct pbl_net__ipv6_ifaddr *ifa = &s_nif.ipv6_addrs[i];

    if (ifa->state != PBL_NET__IPV6_ADDR_FREE && memcmp(ifa->addr.b, s_prefix, 8) == 0) {
      return ifa;
    }
  }

  return nullptr;
}

static void prv_advertise(uint16_t lifetime_s, uint32_t valid_s, uint32_t preferred_s) {
  uint8_t f[128], msg[56];
  uint8_t mac[6];

  prv_mcast_mac(&s_all_nodes, mac);
  net_test_rx(
      f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg,
                   prv_ra(msg, lifetime_s, s_prefix, 64U, PIO_L | PIO_A, valid_s, preferred_s)));
}

static int s_replies;

static void prv_replied(void) {
  s_replies++;
}

PBL_TEST_SETUP(net_ipv6) {
  net_test_setup();
  pbl_net__icmpv6_reset();
  pbl_net__ping_reset();
  s_replies = 0;
  pbl_test_assert_eq(pbl_net__random_init(), 0);
}

PBL_TEST_TEARDOWN(net_ipv6) {
  pbl_net__nd_reset(&s_nif);
  net_test_assert_no_leak();
}

PBL_TEST(net_ipv6, link_up_makes_tentative_link_local) {
  const struct pbl_net__ipv6_ifaddr *ifa = &s_nif.ipv6_addrs[0];
  uint8_t mac[6];
  struct pbl_net_ipv6_addr group;

  pbl_net__ipv6_link_up(&s_nif);

  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_TENTATIVE);
  pbl_test_assert(pbl_net__ipv6_is_link_local(&ifa->addr));
  pbl_test_assert(memcmp(&ifa->addr.b[2], (uint8_t[6]){0}, 6) == 0);
  pbl_test_assert(pbl_net__ipv6_link_local(&s_nif) == nullptr);
  pbl_test_assert_eq(s_num_tx, 0);

  pbl_net__ipv6_solicited_node(&ifa->addr, &group);
  prv_mcast_mac(&group, mac);
  // All nodes, all hosts of IPv4, and the solicited-node group
  pbl_test_assert_eq(s_num_filter, 3);
  pbl_test_assert(memcmp(s_filter[0], (uint8_t[6]){0x33, 0x33, 0, 0, 0, 1}, 6) == 0);
  pbl_test_assert(memcmp(s_filter[1], (uint8_t[6]){0x01, 0x00, 0x5E, 0, 0, 1}, 6) == 0);
  pbl_test_assert(memcmp(s_filter[2], mac, 6) == 0);
}

PBL_TEST(net_ipv6, interface_id_hides_mac_and_is_stable) {
  struct pbl_net_ipv6_addr a, b, c;

  pbl_net__ipv6_link_up(&s_nif);
  a = s_nif.ipv6_addrs[0].addr;
  pbl_net__ipv6_link_up(&s_nif);
  b = s_nif.ipv6_addrs[0].addr;
  pbl_test_assert(pbl_net__ipv6_eq(&a, &b));

  // Not the modified EUI-64 of the MAC, and another one per prefix
  pbl_test_assert(!(a.b[11] == 0xFF && a.b[12] == 0xFE));
  pbl_test_assert(pbl_net__ipv6_make_addr(&s_nif, s_prefix, 0U, &c));
  pbl_test_assert(memcmp(&a.b[8], &c.b[8], 8) != 0);
}

PBL_TEST(net_ipv6, dad_then_router_solicitation) {
  const struct pbl_net__ipv6_ifaddr *ifa = &s_nif.ipv6_addrs[0];
  const uint8_t *p;
  struct pbl_net_ipv6_addr src, dst, group;
  uint8_t mac[6];

  pbl_net__ipv6_link_up(&s_nif);
  pbl_net__ipv6_solicited_node(&ifa->addr, &group);
  prv_tick(0U);

  // A report of the group, then the check, both from no address
  pbl_test_assert_eq(s_num_tx, 2);
  p = prv_tx_icmp6(0, MLD_REPORT, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_is_unspecified(&src));
  pbl_test_assert(memcmp(s_tx[0], (uint8_t[6]){0x33, 0x33, 0, 0, 0, 0x16}, 6) == 0);
  pbl_test_assert_eq(s_tx[0][ETH_LEN + 7], 1U);
  pbl_test_assert(memcmp(&s_tx[0][ETH_LEN + IP6_LEN + 2], (uint8_t[4]){5, 2, 0, 0}, 4) == 0);
  pbl_test_assert_eq(pbl_get_be16(&p[6]), 1U);
  pbl_test_assert(memcmp(&p[12], group.b, 16) == 0);

  p = prv_tx_icmp6(1, NS, &src, &dst);
  prv_mcast_mac(&group, mac);
  pbl_test_assert(memcmp(s_tx[1], mac, 6) == 0);
  pbl_test_assert(pbl_net__ipv6_is_unspecified(&src));
  pbl_test_assert(pbl_net__ipv6_eq(&dst, &group));
  pbl_test_assert_eq(s_tx[1][ETH_LEN + 7], 255U);
  pbl_test_assert(memcmp(&p[8], ifa->addr.b, 16) == 0);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[1][ETH_LEN + 4]), 24U);

  // Not in use until the check is over
  prv_tick(500U);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_TENTATIVE);
  pbl_test_assert_eq(s_num_tx, 2);
  prv_tick(500U);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_PREFERRED);

  p = prv_tx_icmp6(2, RS, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &ifa->addr));
  pbl_test_assert(memcmp(&dst.b, (uint8_t[16]){0xFF, 2, [15] = 2}, 16) == 0);
  pbl_test_assert(memcmp(&p[10], s_our_mac, 6) == 0);

  // Three solicitations, four seconds apart, without an answer
  // The group is reported again, from the address
  p = prv_tx_icmp6(3, MLD_REPORT, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &ifa->addr));
  pbl_test_assert(memcmp(&p[12], group.b, 16) == 0);

  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 4);
  prv_tick(3000U);
  prv_tick(4000U);
  prv_tick(4000U);
  pbl_test_assert_eq(s_num_tx, 6);
}

PBL_TEST(net_ipv6, dad_conflicts_take_another_address) {
  struct pbl_net__ipv6_ifaddr *ifa = &s_nif.ipv6_addrs[0];
  uint8_t f[128], msg[32], mac[6];
  struct pbl_net_ipv6_addr first, group;

  pbl_net__ipv6_link_up(&s_nif);
  prv_tick(0U);
  first = ifa->addr;

  // Another node checking the same address
  pbl_net__ipv6_solicited_node(&first, &group);
  prv_mcast_mac(&group, mac);
  net_test_rx(
      f, prv_icmp6(f, mac, s_peer_mac, &s_unspec, &group, 255U, msg, prv_ns(msg, &first, nullptr)));

  pbl_test_assert_eq(s_nif.stats.dad_failures, 1);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_TENTATIVE);
  pbl_test_assert_eq(ifa->dad_counter, 1);
  pbl_test_assert(!pbl_net__ipv6_eq(&ifa->addr, &first));
  pbl_test_assert(pbl_net__ipv6_is_link_local(&ifa->addr));

  // Another node using it, defending it with an advertisement from it
  prv_tick(1000U);
  net_test_rx(f, prv_icmp6(f, s_bcast_mac, s_peer_mac, &ifa->addr, &s_all_nodes, 255U, msg,
                           prv_na(msg, &ifa->addr, NA_O, s_peer_mac)));
  pbl_test_assert_eq(s_nif.stats.dad_failures, 2);
  pbl_test_assert_eq(ifa->dad_counter, 2);

  // Or from another of its addresses
  prv_tick(1000U);
  net_test_rx(f, prv_icmp6(f, s_bcast_mac, s_peer_mac, &s_peer_ll, &s_all_nodes, 255U, msg,
                           prv_na(msg, &ifa->addr, NA_O, s_peer_mac)));
  pbl_test_assert_eq(s_nif.stats.dad_failures, 3);
  pbl_test_assert_eq(ifa->dad_counter, 3);
}

PBL_TEST(net_ipv6, dad_gives_up) {
  struct pbl_net__ipv6_ifaddr *ifa = &s_nif.ipv6_addrs[0];
  uint8_t f[128], msg[32], mac[6];
  struct pbl_net_ipv6_addr group;

  pbl_net__ipv6_link_up(&s_nif);

  for (int i = 0; i < 4; i++) {
    pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_TENTATIVE);
    prv_tick(1000U);
    pbl_net__ipv6_solicited_node(&ifa->addr, &group);
    prv_mcast_mac(&group, mac);
    net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_unspec, &group, 255U, msg,
                             prv_ns(msg, &ifa->addr, nullptr)));
  }

  pbl_test_assert_eq(s_nif.stats.dad_failures, 4);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_FREE);
  pbl_test_assert_eq(s_num_filter, 2);
}

PBL_TEST(net_ipv6, tentative_address_takes_nothing) {
  uint8_t f[256];

  pbl_net__ipv6_link_up(&s_nif);
  s_ll = s_nif.ipv6_addrs[0].addr;

  net_test_rx(f, prv_ping_ll(f, &s_ll, 8U));
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv6, solicitation_for_us_is_answered) {
  const uint8_t *p;
  struct pbl_net_ipv6_addr src, dst;

  prv_ready();
  prv_learn_peer();
  s_num_tx = 0;

  uint8_t f[128], msg[32], mac[6];
  struct pbl_net_ipv6_addr group;
  pbl_net__ipv6_solicited_node(&s_ll, &group);
  prv_mcast_mac(&group, mac);
  net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &group, 255U, msg,
                           prv_ns(msg, &s_ll, s_peer_mac)));

  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(memcmp(s_tx[0], s_peer_mac, 6) == 0);
  p = prv_tx_icmp6(0, NA, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &s_ll));
  pbl_test_assert(pbl_net__ipv6_eq(&dst, &s_peer_ll));
  pbl_test_assert_eq(s_tx[0][ETH_LEN + 7], 255U);
  pbl_test_assert_eq(pbl_get_be32(&p[4]), NA_S | NA_O);
  pbl_test_assert(memcmp(&p[8], s_ll.b, 16) == 0);
  pbl_test_assert(memcmp(&p[24], (uint8_t[2]){2, 1}, 2) == 0);
  pbl_test_assert(memcmp(&p[26], s_our_mac, 6) == 0);
}

PBL_TEST(net_ipv6, bad_solicitations_ignored) {
  uint8_t f[128], msg[40], mac[6];
  struct pbl_net_ipv6_addr group, other = s_ll;
  size_t n;

  prv_ready();
  pbl_net__ipv6_solicited_node(&s_ll, &group);
  prv_mcast_mac(&group, mac);

  // Routed here, not from the link
  net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &group, 254U, msg,
                           prv_ns(msg, &s_ll, s_peer_mac)));
  // A duplicate check with a link address
  net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_unspec, &group, 255U, msg,
                           prv_ns(msg, &s_ll, s_peer_mac)));
  // For another address
  other.b[15] ^= 1U;
  net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &group, 255U, msg,
                           prv_ns(msg, &other, s_peer_mac)));
  // A zero-length option
  n = prv_ns(msg, &s_ll, s_peer_mac);
  msg[25] = 0U;
  net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &group, 255U, msg, n));
  // An option past the end
  n = prv_ns(msg, &s_ll, s_peer_mac);
  msg[25] = 2U;
  net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &group, 255U, msg, n));
  // Bad checksum
  n = prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &group, 255U, msg, prv_ns(msg, &s_ll, nullptr));
  f[ETH_LEN + IP6_LEN + 2] ^= 1U;
  net_test_rx(f, n);
  // A code
  n = prv_ns(msg, &s_ll, nullptr);
  msg[1] = 1U;
  net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &group, 255U, msg, n));
  // Truncated
  net_test_rx(f, prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &group, 255U, msg, 20U));

  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv6, duplicate_check_of_our_address_is_defended) {
  uint8_t f[128], msg[32], mac[6];
  const uint8_t *p;
  struct pbl_net_ipv6_addr group, src, dst;

  prv_ready();
  pbl_net__ipv6_solicited_node(&s_ll, &group);
  prv_mcast_mac(&group, mac);
  net_test_rx(
      f, prv_icmp6(f, mac, s_peer_mac, &s_unspec, &group, 255U, msg, prv_ns(msg, &s_ll, nullptr)));

  pbl_test_assert_eq(s_num_tx, 1);
  p = prv_tx_icmp6(0, NA, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&dst, &s_all_nodes));
  pbl_test_assert_eq(pbl_get_be32(&p[4]), NA_O);
  pbl_test_assert_eq(s_nif.ipv6_addrs[0].state, PBL_NET__IPV6_ADDR_PREFERRED);
}

PBL_TEST(net_ipv6, ping_is_answered) {
  uint8_t f[1600];
  const uint8_t *p;
  struct pbl_net_ipv6_addr src, dst;

  prv_ready();
  prv_learn_peer();
  net_test_rx(f, prv_ping_ll(f, &s_ll, 56U));

  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(memcmp(s_tx[0], s_peer_mac, 6) == 0);
  p = prv_tx_icmp6(0, ECHO_REPLY, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &s_ll));
  pbl_test_assert(pbl_net__ipv6_eq(&dst, &s_peer_ll));
  pbl_test_assert_eq(s_tx[0][ETH_LEN + 7], 64U);
  pbl_test_assert(memcmp(&p[4], &f[ETH_LEN + IP6_LEN + 4], 4U + 56U) == 0);
}

// With the controller inserting the checksums, they are left zero and the frame marked, but for
// MLD reports, whose hop-by-hop header the controller does not see past
PBL_TEST(net_ipv6, checksums_offloaded_without_extension_headers) {
  uint8_t f[1600];
  const uint8_t *ip;

  s_nif.tx_csum = true;
  pbl_net__ipv6_link_up(&s_nif);
  prv_tick(0U);

  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert_eq(s_tx[0][ETH_LEN + 6], PBL_NET__IP_PROTO_HOPOPT);
  pbl_test_assert_eq(s_tx_flags[0], 0U);
  ip = &s_tx[0][ETH_LEN];
  pbl_test_assert_eq(
      pbl_net__ipv6_cksum((const struct pbl_net_ipv6_addr *)&ip[8],
                          (const struct pbl_net_ipv6_addr *)&ip[24], PBL_NET__IP_PROTO_ICMPV6,
                          &ip[IP6_LEN + 8], pbl_get_be16(&ip[4]) - 8U),
      0);
  pbl_test_assert(s_tx_flags[1] & PBL_NET__BUF_TX_CSUM);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[1][ETH_LEN + IP6_LEN + 2]), 0U);

  prv_tick(1000U);
  s_ll = s_nif.ipv6_addrs[0].addr;
  prv_tick(4000U);
  prv_tick(4000U);
  s_num_tx = 0;
  prv_learn_peer();
  net_test_rx(f, prv_ping_ll(f, &s_ll, 56U));

  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(s_tx_flags[0] & PBL_NET__BUF_TX_CSUM);
  pbl_test_assert_eq(s_tx[0][ETH_LEN + IP6_LEN], ECHO_REPLY);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][ETH_LEN + IP6_LEN + 2]), 0U);
}

PBL_TEST(net_ipv6, ping_of_mtu_size) {
  uint8_t f[1600];

  prv_ready();
  prv_learn_peer();

  net_test_rx(f, prv_ping_ll(f, &s_ll, 1500U - IP6_LEN - 8U));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(s_tx_len[0], ETH_LEN + 1500U);
}

PBL_TEST(net_ipv6, ping_to_group_not_answered) {
  uint8_t f[256], msg[64], mac[6];

  prv_ready();
  prv_learn_peer();
  prv_mcast_mac(&s_all_nodes, mac);
  net_test_rx(f,
              prv_icmp6(f, mac, s_peer_mac, &s_peer_ll, &s_all_nodes, 64U, msg, prv_echo(msg, 8U)));

  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv6, groups_not_joined_dropped) {
  const struct pbl_net_ipv6_addr other = {
    {0xFF, 0x02, [11] = 1, [12] = 0xFF, [13] = 1, [14] = 2, [15] = 3}
  };
  uint8_t f[256], msg[64], mac[6];

  prv_ready();
  prv_mcast_mac(&other, mac);
  net_test_rx(
      f, prv_icmp6(f, mac, s_peer_mac, &s_unspec, &other, 255U, msg, prv_ns(msg, &s_ll, nullptr)));

  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(s_nif.stats.rx_dropped, 1);
}

PBL_TEST(net_ipv6, martian_sources_dropped) {
  const struct pbl_net_ipv6_addr loopback = {{[15] = 1}};
  const struct pbl_net_ipv6_addr mapped = {{[10] = 0xFF, [11] = 0xFF, [12] = 10, [15] = 1}};
  uint8_t f[256], msg[64];

  prv_ready();
  prv_learn_peer();

  net_test_rx(
      f, prv_icmp6(f, s_our_mac, s_peer_mac, &s_all_nodes, &s_ll, 64U, msg, prv_echo(msg, 8U)));
  net_test_rx(f,
              prv_icmp6(f, s_our_mac, s_peer_mac, &loopback, &s_ll, 64U, msg, prv_echo(msg, 8U)));
  net_test_rx(f, prv_icmp6(f, s_our_mac, s_peer_mac, &mapped, &s_ll, 64U, msg, prv_echo(msg, 8U)));
  net_test_rx(f, prv_icmp6(f, s_our_mac, s_peer_mac, &s_ll, &s_ll, 64U, msg, prv_echo(msg, 8U)));
  net_test_rx(f,
              prv_icmp6(f, s_our_mac, s_peer_mac, &s_unspec, &s_ll, 64U, msg, prv_echo(msg, 8U)));

  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv6, malformed_headers_dropped) {
  uint8_t f[256];
  size_t n;

  prv_ready();
  prv_learn_peer();

  // Payload length past the frame
  n = prv_ping_ll(f, &s_ll, 8U);
  pbl_put_be16(17U, &f[ETH_LEN + 4]);
  net_test_rx(f, n);
  // Version
  n = prv_ping_ll(f, &s_ll, 8U);
  f[ETH_LEN] = 0x40;
  net_test_rx(f, n);
  // Short header
  net_test_rx(f, ETH_LEN + 39U);

  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(s_nif.stats.rx_dropped, 3);
}

// A ping behind an extension header @p ext of 8 bytes
static void prv_ping_ext(uint8_t first, const uint8_t ext[8]) {
  uint8_t f[256], payload[64], msg[16];
  size_t len = prv_echo(msg, 8U);

  pbl_put_be16(0U, &msg[2]);
  pbl_put_be16(pbl_net__ipv6_cksum(&s_peer_ll, &s_ll, PBL_NET__IP_PROTO_ICMPV6, msg, len), &msg[2]);
  memcpy(payload, ext, 8);
  memcpy(&payload[8], msg, len);
  net_test_rx(f,
              prv_ip6(f, s_our_mac, s_peer_mac, &s_peer_ll, &s_ll, first, 64U, payload, 8U + len));
}

PBL_TEST(net_ipv6, extension_headers) {
  prv_ready();
  prv_learn_peer();

  // Padding, and an unknown option to skip
  prv_ping_ext(0U, (uint8_t[8]){58, 0, 1, 1, 0, 0x1E, 1, 0});
  pbl_test_assert_eq(s_num_tx, 1);
  // A routing header with no segments left, and destination options
  prv_ping_ext(43U, (uint8_t[8]){58, 0, 0, 0, 0, 0, 0, 0});
  prv_ping_ext(60U, (uint8_t[8]){58, 0, 1, 4, 0, 0, 0, 0});
  pbl_test_assert_eq(s_num_tx, 3);

  // An unknown option to drop the packet for
  prv_ping_ext(0U, (uint8_t[8]){58, 0, 0x9E, 1, 0, 1, 1, 0});
  // Routing through us
  prv_ping_ext(43U, (uint8_t[8]){58, 0, 0, 1, 0, 0, 0, 0});
  // A fragment
  prv_ping_ext(44U, (uint8_t[8]){58, 0, 0, 0, 0, 0, 0, 1});
  // Hop-by-hop not first
  prv_ping_ext(60U, (uint8_t[8]){0, 0, 1, 4, 0, 0, 0, 0});
  // Option past the header
  prv_ping_ext(0U, (uint8_t[8]){58, 0, 1, 7, 0, 0, 0, 0});
  // Header past the packet
  prv_ping_ext(60U, (uint8_t[8]){58, 9, 1, 4, 0, 0, 0, 0});
  // Nothing behind
  prv_ping_ext(60U, (uint8_t[8]){59, 0, 1, 4, 0, 0, 0, 0});

  pbl_test_assert_eq(s_num_tx, 3);
}

PBL_TEST(net_ipv6, too_many_extension_headers) {
  uint8_t f[256], payload[128], msg[16];
  size_t len = prv_echo(msg, 8U);
  size_t n = 0U;

  prv_ready();
  prv_learn_peer();

  pbl_put_be16(0U, &msg[2]);
  pbl_put_be16(pbl_net__ipv6_cksum(&s_peer_ll, &s_ll, PBL_NET__IP_PROTO_ICMPV6, msg, len), &msg[2]);
  for (int i = 0; i < 6; i++) {
    const uint8_t ext[8] = {i == 5 ? 58 : 60, 0, 1, 4, 0, 0, 0, 0};

    memcpy(&payload[n], ext, 8);
    n += 8U;
  }
  memcpy(&payload[n], msg, len);
  net_test_rx(f, prv_ip6(f, s_our_mac, s_peer_mac, &s_peer_ll, &s_ll, 60U, 64U, payload, n + len));

  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv6, resolution_then_reply) {
  uint8_t f[256], msg[32], mac[6];
  const uint8_t *p;
  struct pbl_net_ipv6_addr src, dst, group;

  prv_ready();

  // A ping from a neighbor we do not know: resolved first, answered then
  net_test_rx(f, prv_ping_ll(f, &s_ll, 8U));
  pbl_test_assert_eq(s_num_tx, 1);
  p = prv_tx_icmp6(0, NS, &src, &dst);
  pbl_net__ipv6_solicited_node(&s_peer_ll, &group);
  prv_mcast_mac(&group, mac);
  pbl_test_assert(memcmp(s_tx[0], mac, 6) == 0);
  pbl_test_assert(pbl_net__ipv6_eq(&dst, &group));
  pbl_test_assert(pbl_net__ipv6_eq(&src, &s_ll));
  pbl_test_assert(memcmp(&p[8], s_peer_ll.b, 16) == 0);
  pbl_test_assert(memcmp(&p[26], s_our_mac, 6) == 0);

  net_test_rx(f, prv_icmp6(f, s_our_mac, s_peer_mac, &s_peer_ll, &s_ll, 255U, msg,
                           prv_na(msg, &s_peer_ll, NA_S | NA_O, s_peer_mac)));
  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert(memcmp(s_tx[1], s_peer_mac, 6) == 0);
  (void)prv_tx_icmp6(1, ECHO_REPLY, &src, &dst);
}

PBL_TEST(net_ipv6, unanswered_resolution_gives_up) {
  uint8_t f[256];

  prv_ready();
  net_test_rx(f, prv_ping_ll(f, &s_ll, 8U));
  pbl_test_assert_eq(pbl_net__buf_available(PBL_NET__BUF_TX), CONFIG_NET_BUF_TX_COUNT - 1);

  prv_tick(1000U);
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 3);
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 3);
  pbl_test_assert_eq(s_nif.stats.tx_dropped, 1);
}

PBL_TEST(net_ipv6, advertisements_cannot_redirect) {
  const uint8_t evil[6] = {0x02, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE};
  uint8_t f[256], msg[32], mac[6];

  prv_ready();
  prv_learn_peer();

  // Unsolicited, overriding, to all nodes and to us
  prv_mcast_mac(&s_all_nodes, mac);
  net_test_rx(f, prv_icmp6(f, mac, evil, &s_peer_ll, &s_all_nodes, 255U, msg,
                           prv_na(msg, &s_peer_ll, NA_O, evil)));
  net_test_rx(f, prv_icmp6(f, s_our_mac, evil, &s_peer_ll, &s_ll, 255U, msg,
                           prv_na(msg, &s_peer_ll, NA_S | NA_O, evil)));
  pbl_test_assert_eq(s_num_tx, 0);

  net_test_rx(f, prv_ping_ll(f, &s_ll, 8U));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(memcmp(s_tx[0], s_peer_mac, 6) == 0);
}

PBL_TEST(net_ipv6, unreachability_detection) {
  uint8_t f[256], msg[32];
  struct pbl_net_ipv6_addr src, dst;

  prv_ready();
  prv_learn_peer();

  // Stale, then used: probed after a delay, straight to the neighbor
  net_test_rx(f, prv_ping_ll(f, &s_ll, 8U));
  pbl_test_assert_eq(s_num_tx, 1);
  prv_tick(5000U);
  pbl_test_assert_eq(s_num_tx, 2);
  (void)prv_tx_icmp6(1, NS, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&dst, &s_peer_ll));
  pbl_test_assert(memcmp(s_tx[1], s_peer_mac, 6) == 0);

  // Answered: reachable again
  net_test_rx(f, prv_icmp6(f, s_our_mac, s_peer_mac, &s_peer_ll, &s_ll, 255U, msg,
                           prv_na(msg, &s_peer_ll, NA_S, nullptr)));
  prv_tick(1000U);
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 2);

  // Until it stops answering
  prv_tick(30000U);
  net_test_rx(f, prv_ping_ll(f, &s_ll, 8U));
  prv_tick(5000U);
  prv_tick(1000U);
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 6);
  prv_tick(1000U);
  net_test_rx(f, prv_ping_ll(f, &s_ll, 8U));
  pbl_test_assert_eq(s_num_tx, 7);
  (void)prv_tx_icmp6(6, NS, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_is_mcast(&dst));
}

PBL_TEST(net_ipv6, autoconfiguration) {
  const struct pbl_net__ipv6_ifaddr *ifa;
  struct pbl_net_ipv6_addr global;
  uint8_t f[256];
  struct pbl_net_ipv6_addr src, dst;

  prv_ready();
  prv_advertise(1800U, 86400U, 14400U);

  ifa = prv_global();
  pbl_test_assert(ifa != nullptr);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_TENTATIVE);
  pbl_test_assert(memcmp(&ifa->addr.b[8], &s_ll.b[8], 8) != 0);
  pbl_test_assert_eq(s_num_filter, 4);

  prv_tick(1000U);
  prv_tick(1000U);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_PREFERRED);
  global = ifa->addr;

  // Solicitations stop once a router has answered
  s_num_tx = 0;
  prv_tick(4000U);
  pbl_test_assert_eq(s_num_tx, 0);

  // A ping from afar goes back through the router, from the global address
  uint8_t msg[64];
  net_test_rx(f, prv_icmp6(f, s_our_mac, s_gw_mac, &s_far, &global, 60U, msg, prv_echo(msg, 8U)));
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert(memcmp(s_tx[0], s_gw_mac, 6) == 0);
  (void)prv_tx_icmp6(0, ECHO_REPLY, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &global));
  pbl_test_assert(pbl_net__ipv6_eq(&dst, &s_far));

  pbl_test_assert_eq(pbl_net__ipv6_select_src(&s_nif, &s_far, &src), 0);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &global));
  pbl_test_assert_eq(pbl_net__ipv6_select_src(&s_nif, &s_peer_ll, &src), 0);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &s_ll));
}

PBL_TEST(net_ipv6, lifetimes) {
  const struct pbl_net__ipv6_ifaddr *ifa;

  prv_ready();
  prv_advertise(1800U, 86400U, 10U);
  ifa = prv_global();
  prv_tick(1000U);
  prv_tick(1000U);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_PREFERRED);

  prv_tick(9000U);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_DEPRECATED);

  // A short valid lifetime cuts a long one down to two hours only
  prv_advertise(1800U, 60U, 0U);
  pbl_test_assert_eq(ifa->valid_until_ms, s_now_ms + 7200U * 1000U);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_DEPRECATED);

  prv_tick(7200U * 1000U);
  pbl_test_assert_eq(ifa->state, PBL_NET__IPV6_ADDR_FREE);
}

PBL_TEST(net_ipv6, router_lifetime_zero_removes_route) {
  struct pbl_net_ipv6_addr nh;

  prv_ready();
  prv_advertise(1800U, 86400U, 14400U);
  pbl_test_assert_eq(pbl_net__nd_next_hop(&s_nif, &s_far, &nh), 0);
  pbl_test_assert(pbl_net__ipv6_eq(&nh, &s_router_ll));

  prv_advertise(0U, 86400U, 14400U);
  pbl_test_assert_eq(pbl_net__nd_next_hop(&s_nif, &s_far, &nh), -ENETUNREACH);

  // The prefix stays on the link
  struct pbl_net_ipv6_addr on_link = {0};
  memcpy(on_link.b, s_prefix, 8);
  on_link.b[15] = 7U;
  pbl_test_assert_eq(pbl_net__nd_next_hop(&s_nif, &on_link, &nh), 0);
  pbl_test_assert(pbl_net__ipv6_eq(&nh, &on_link));
}

PBL_TEST(net_ipv6, bad_advertisements_ignored) {
  uint8_t f[256], msg[64], mac[6];
  struct pbl_net_ipv6_addr nh;
  size_t n;

  prv_ready();
  prv_mcast_mac(&s_all_nodes, mac);

  // Not from a link-local address
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_far, &s_all_nodes, 255U, msg,
                           prv_ra(msg, 1800U, s_prefix, 64U, PIO_A, 600U, 600U)));
  // Not from the link
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 64U, msg,
                           prv_ra(msg, 1800U, s_prefix, 64U, PIO_A, 600U, 600U)));
  // A prefix not of 64 bits, a preferred lifetime past the valid one
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg,
                           prv_ra(msg, 0U, s_prefix, 48U, PIO_A, 600U, 600U)));
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg,
                           prv_ra(msg, 0U, s_prefix, 64U, PIO_A, 600U, 601U)));
  // A link-local prefix
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg,
                           prv_ra(msg, 0U, (uint8_t[8]){0xFE, 0x80}, 64U, PIO_A, 600U, 600U)));
  // A truncated prefix option
  n = prv_ra(msg, 1800U, s_prefix, 64U, PIO_A, 600U, 600U);
  msg[25] = 3U;
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg, n));

  pbl_test_assert(prv_global() == nullptr);
  pbl_test_assert_eq(pbl_net__nd_next_hop(&s_nif, &s_far, &nh), -ENETUNREACH);
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_ipv6, prefixes_past_the_slots_ignored) {
  uint8_t f[256], msg[64], mac[6];

  prv_ready();
  prv_mcast_mac(&s_all_nodes, mac);

  for (uint8_t i = 0U; i < 8U; i++) {
    uint8_t prefix[8] = {0x20, 0x01, 0x0D, 0xB8, 0, i};

    net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg,
                             prv_ra(msg, 1800U, prefix, 64U, PIO_A | PIO_L, 600U, 600U)));
  }

  for (size_t i = 0; i < CONFIG_NET_IPV6_ADDRS; i++) {
    pbl_test_assert(s_nif.ipv6_addrs[i].state != PBL_NET__IPV6_ADDR_FREE);
  }
  pbl_test_assert(pbl_net__ipv6_is_link_local(&s_nif.ipv6_addrs[0].addr));
}

PBL_TEST(net_ipv6, mtu_option) {
  uint8_t f[256], msg[64], mac[6];
  size_t n;

  prv_ready();
  prv_mcast_mac(&s_all_nodes, mac);

  n = prv_ra(msg, 1800U, s_prefix, 64U, PIO_A, 600U, 600U);
  msg[n] = 5U;
  msg[n + 1] = 1U;
  pbl_put_be32(1280U, &msg[n + 4]);
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg, n + 8U));
  pbl_test_assert_eq(s_nif.ipv6_mtu, 1280U);

  // Never below the minimum or above the link's
  pbl_put_be32(1279U, &msg[n + 4]);
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg, n + 8U));
  pbl_put_be32(9000U, &msg[n + 4]);
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg, n + 8U));
  pbl_test_assert_eq(s_nif.ipv6_mtu, 1280U);
}

static size_t prv_query(uint8_t *f, uint8_t hop, bool router_alert) {
  uint8_t payload[64] = {58, 0, router_alert ? 5 : 1, 2, 0, 0, 1, 0};
  uint8_t *q = &payload[8];
  uint8_t mac[6];

  memset(q, 0, 28);
  q[0] = MLD_QUERY;
  pbl_put_be16(1000U, &q[4]);
  pbl_put_be16(pbl_net__ipv6_cksum(&s_router_ll, &s_all_nodes, PBL_NET__IP_PROTO_ICMPV6, q, 28U),
               &q[2]);
  prv_mcast_mac(&s_all_nodes, mac);

  return prv_ip6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 0U, hop, payload, 36U);
}

PBL_TEST(net_ipv6, queries_answered_once_a_tick) {
  const uint8_t *p;
  struct pbl_net_ipv6_addr src, dst, group;
  uint8_t f[256];

  prv_ready();

  net_test_rx(f, prv_query(f, 255U, true));
  net_test_rx(f, prv_query(f, 1U, false));
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 0);

  for (int i = 0; i < 10; i++) {
    net_test_rx(f, prv_query(f, 1U, true));
  }
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 1);

  p = prv_tx_icmp6(0, MLD_REPORT, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &s_ll));
  pbl_test_assert_eq(pbl_get_be16(&p[6]), 1U);
  pbl_test_assert_eq(p[8], 2U);
  pbl_net__ipv6_solicited_node(&s_ll, &group);
  pbl_test_assert(memcmp(&p[12], group.b, 16) == 0);
}

PBL_TEST(net_ipv6, link_up_starts_over) {
  struct pbl_net_ipv6_addr nh;

  prv_ready();
  prv_advertise(1800U, 86400U, 14400U);
  pbl_test_assert(prv_global() != nullptr);

  pbl_net__ipv6_link_up(&s_nif);
  pbl_test_assert(prv_global() == nullptr);
  pbl_test_assert_eq(s_nif.ipv6_addrs[0].state, PBL_NET__IPV6_ADDR_TENTATIVE);
  pbl_test_assert_eq(pbl_net__nd_next_hop(&s_nif, &s_far, &nh), -ENETUNREACH);
}

PBL_TEST(net_ipv6, neighbors_wait_with_half_the_tx_buffers_at_most) {
  const struct pbl_net_ipv6_addr peers[] = {
    s_peer_ll,
    s_router_ll,
    {{0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x03}},
  };
  uint8_t f[256], msg[64];

  prv_ready();

  // Replies to neighbors not resolved yet
  for (size_t i = 0; i < sizeof(peers) / sizeof(peers[0]); i++) {
    net_test_rx(f,
                prv_icmp6(f, s_our_mac, s_peer_mac, &peers[i], &s_ll, 64U, msg, prv_echo(msg, 8U)));
  }

  pbl_test_assert(s_nif.stats.tx_dropped >= 1U);
  pbl_test_assert_eq(pbl_net__buf_available(PBL_NET__BUF_TX),
                     CONFIG_NET_BUF_TX_COUNT - PBL_NET__BUF_MAX_PARKED);
}

PBL_TEST(net_ipv6, ping_gets_its_reply) {
  struct pbl_net_ipv6_addr src, dst;
  uint8_t f[256], msg[64];
  const uint8_t *p;
  size_t len;

  prv_ready();
  prv_learn_peer();
  pbl_test_assert_eq(pbl_net__ping_ipv6(&s_nif, &s_peer_ll, 3U, 16U, prv_replied), 0);
  pbl_test_assert_eq(s_num_tx, 1);
  p = prv_tx_icmp6(0, ECHO_REQUEST, &src, &dst);
  pbl_test_assert(pbl_net__ipv6_eq(&src, &s_ll));
  pbl_test_assert(pbl_net__ipv6_eq(&dst, &s_peer_ll));
  pbl_test_assert_eq(pbl_get_be16(&p[6]), 3U);
  pbl_test_assert_eq(pbl_net__ping_ipv6(&s_nif, &s_peer_ll, 4U, 16U, prv_replied), -EBUSY);

  len = 8U + 16U;
  memcpy(msg, p, len);
  msg[0] = ECHO_REPLY;
  net_test_rx(f, prv_icmp6(f, s_our_mac, s_peer_mac, &s_router_ll, &s_ll, 64U, msg, len));
  pbl_test_assert_eq(s_replies, 0);
  net_test_rx(f, prv_icmp6(f, s_our_mac, s_peer_mac, &s_peer_ll, &s_ll, 64U, msg, len));
  pbl_test_assert_eq(s_replies, 1);
  pbl_net__ping_end();
}

PBL_TEST(net_ipv6, ping_needs_an_address) {
  pbl_test_assert_eq(pbl_net__ping_ipv6(&s_nif, &s_peer_ll, 1U, 8U, prv_replied), -EADDRNOTAVAIL);
  prv_ready();
  pbl_test_assert_eq(pbl_net__ping_ipv6(&s_nif, &s_peer_ll, 1U, 1453U, prv_replied), -EMSGSIZE);
}

PBL_TEST(net_ipv6, dns_servers_advertised) {
  static const uint8_t server[16] = {0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x53};
  struct pbl_net_sockaddr out[4];
  uint8_t f[256], msg[128], mac[6];
  size_t n;

  prv_ready();
  pbl_net__dns_reset();

  // An RDNSS option of the server and a multicast address, which is not taken
  n = prv_ra(msg, 1800U, s_prefix, 64U, PIO_L | PIO_A, 3600U, 1800U);
  msg[n] = 25U;
  msg[n + 1] = 5U;
  pbl_put_be32(600U, &msg[n + 4]);
  memcpy(&msg[n + 8], server, 16);
  memcpy(&msg[n + 24], s_all_nodes.b, 16);
  n += 40U;
  prv_mcast_mac(&s_all_nodes, mac);
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg, n));

  pbl_test_assert_eq(pbl_net_get_dns(out, 4), 1);
  pbl_test_assert(memcmp(out[0].ipv6.b, server, 16) == 0);

  // A lifetime of 0 takes them away
  pbl_put_be32(0U, &msg[56 + 4]);
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg, n));
  pbl_test_assert_eq(pbl_net_get_dns(out, 4), 0);
}

static size_t prv_rdnss(uint8_t *o, uint32_t lifetime_s, const struct pbl_net_ipv6_addr *server) {
  memset(o, 0, 8U);
  o[0] = 25U;
  o[1] = 3U;
  pbl_put_be32(lifetime_s, &o[4]);
  memcpy(&o[8], server->b, 16);

  return 24U;
}

// An advertisement of the router with @p n servers, each in an option of its own
static void prv_rx_rdnss(size_t n, const struct pbl_net_ipv6_addr *servers,
                         const uint32_t *lifetimes_s) {
  uint8_t f[256], msg[160], mac[6];
  size_t len = prv_ra(msg, 1800U, s_prefix, 64U, PIO_L | PIO_A, 3600U, 1800U);

  for (size_t i = 0U; i < n; i++) {
    len += prv_rdnss(&msg[len], lifetimes_s[i], &servers[i]);
  }
  prv_mcast_mac(&s_all_nodes, mac);
  net_test_rx(f, prv_icmp6(f, mac, s_gw_mac, &s_router_ll, &s_all_nodes, 255U, msg, len));
}

PBL_TEST(net_ipv6, dns_servers_each_with_a_lifetime) {
  static const struct pbl_net_ipv6_addr servers[] = {
    {{0x20, 0x01, 0x0D, 0xB8, [15] = 0x53}},
    {{0xFE, 0x80, [15] = 0x54}},
  };
  const struct pbl_net_sockaddr dhcp = {.family = PBL_NET_IPV4, .ipv4 = {{192, 168, 1, 1}}};
  struct pbl_net_sockaddr out[4];

  prv_ready();
  pbl_net__dns_reset();

  prv_rx_rdnss(2U, servers, (uint32_t[]){600U, 600U});
  pbl_net__dns_set_servers(&s_nif, PBL_NET__DNS_DHCP, &dhcp, 1U, 600U);
  prv_rx_rdnss(2U, servers, (uint32_t[]){600U, 600U});
  pbl_test_assert_eq(pbl_net_get_dns(out, 4), 3);
  pbl_test_assert_eq(out[0].family, PBL_NET_IPV4);
  pbl_test_assert_mem_eq(out[1].ipv6.b, servers[0].b, 16);
  pbl_test_assert_eq(out[1].scope, 0U);
  // On the link it was advertised on
  pbl_test_assert_mem_eq(out[2].ipv6.b, servers[1].b, 16);
  pbl_test_assert_eq(out[2].scope, s_nif.index);

  // One retired leaves the others
  prv_rx_rdnss(2U, servers, (uint32_t[]){600U, 0U});
  pbl_test_assert_eq(pbl_net_get_dns(out, 4), 2);
  pbl_test_assert_mem_eq(out[1].ipv6.b, servers[0].b, 16);

  // Those of routers go with the link
  pbl_net__ipv6_link_up(&s_nif);
  pbl_test_assert_eq(pbl_net_get_dns(out, 4), 1);
  pbl_test_assert_eq(out[0].family, PBL_NET_IPV4);
}

PBL_TEST(net_ipv6, groups_reported_from_the_address) {
  const struct pbl_net_sockaddr g = {.family = PBL_NET_IPV6, .ipv6 = {{0xFF, 0x05, [15] = 0x77}}};
  int reports = 0;

  s_nif.link_up = false;
  pbl_test_assert(pbl_net__mcast_join(&s_nif, &g) >= 0);
  s_num_tx = 0;
  s_nif.link_up = true;
  pbl_net__ipv6_link_up(&s_nif);
  prv_tick(0U);
  prv_tick(1000U);

  for (int i = 0; i < s_num_tx; i++) {
    const uint8_t *ip = &s_tx[i][ETH_LEN];
    const uint8_t *p = &ip[IP6_LEN + 8U];

    // A hop-by-hop header, then a report whose first record is the group's
    if (ip[6] == PBL_NET__IP_PROTO_HOPOPT && p[0] == MLD_REPORT &&
        memcmp(&p[12], g.ipv6.b, 16) == 0 && memcmp(&ip[8], s_nif.ipv6_addrs[0].addr.b, 16) == 0) {
      reports++;
    }
  }
  pbl_test_assert_eq(reports, 1);
}
