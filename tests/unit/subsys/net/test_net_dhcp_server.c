/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/dhcp_server.h>

#define ETH_LEN 14U
#define IP4_LEN 20U
#define UDP_LEN 8U
#define OPTIONS 240U

#define DISCOVER 1U
#define OFFER    2U
#define REQUEST  3U
#define DECLINE  4U
#define ACK      5U
#define NAK      6U
#define RELEASE  7U
#define INFORM   8U

static const struct pbl_net_ipv4_addr s_our_ip = {{192, 168, 4, 1}};
static const struct pbl_net_ipv4_addr s_none = {{0, 0, 0, 0}};
static const struct pbl_net_ipv4_addr s_first = {{192, 168, 4, 2}};
static const struct pbl_net_ipv4_addr s_second = {{192, 168, 4, 3}};
static const struct pbl_net_ipv4_addr s_other_server = {{192, 168, 4, 254}};
static const uint8_t s_host_a[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0xA0};
static const uint8_t s_host_b[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0xB0};

// A reply of the server, checked
struct reply {
  uint8_t type;
  uint32_t xid;
  struct pbl_net_ipv4_addr yiaddr;
  struct pbl_net_ipv4_addr dst;
  uint8_t dst_mac[6];
  uint8_t chaddr[6];
  struct pbl_net_ipv4_addr mask;
  struct pbl_net_ipv4_addr router;
  struct pbl_net_ipv4_addr dns;
  struct pbl_net_ipv4_addr server_id;
  uint32_t lease_s;
  bool has_router;
  bool has_dns;
  bool has_lease;
};

static struct reply prv_reply(int i) {
  const uint8_t *f = s_tx[i];
  const uint8_t *ip = &f[ETH_LEN];
  const uint8_t *udp = &ip[IP4_LEN];
  const uint8_t *m = &udp[UDP_LEN];
  size_t udp_len = s_tx_len[i] - ETH_LEN - IP4_LEN;
  struct pbl_net_ipv4_addr src;
  struct reply r = {0};

  pbl_test_assert(i < s_num_tx);
  pbl_test_assert_eq(pbl_get_be16(&f[12]), PBL_NET__ETHERTYPE_IPV4);
  pbl_test_assert_eq(ip[9], PBL_NET__IP_PROTO_UDP);
  pbl_test_assert_eq(pbl_get_be16(&udp[0]), 67U);
  pbl_test_assert_eq(pbl_get_be16(&udp[2]), 68U);
  memcpy(src.b, &ip[12], 4);
  memcpy(r.dst.b, &ip[16], 4);
  pbl_test_assert(memcmp(src.b, s_our_ip.b, 4) == 0);
  pbl_test_assert_eq(pbl_net__ipv4_cksum(&src, &r.dst, PBL_NET__IP_PROTO_UDP, udp, udp_len), 0);
  memcpy(r.dst_mac, f, 6);

  pbl_test_assert_eq(m[0], 2U);
  pbl_test_assert_eq(pbl_get_be32(&m[236]), 0x63825363U);
  r.xid = pbl_get_be32(&m[4]);
  memcpy(r.yiaddr.b, &m[16], 4);
  memcpy(r.chaddr, &m[28], 6);

  for (size_t o = OPTIONS; o < udp_len - UDP_LEN && m[o] != 255U;) {
    const uint8_t *v = &m[o + 2U];

    if (m[o] == 0U) {
      o++;
      continue;
    }
    switch (m[o]) {
      case 53U:
        r.type = v[0];
        break;
      case 1U:
        memcpy(r.mask.b, v, 4);
        break;
      case 3U:
        memcpy(r.router.b, v, 4);
        r.has_router = true;
        break;
      case 6U:
        memcpy(r.dns.b, v, 4);
        r.has_dns = true;
        break;
      case 54U:
        memcpy(r.server_id.b, v, 4);
        break;
      case 51U:
        r.lease_s = pbl_get_be32(v);
        r.has_lease = true;
        break;
      default:
        break;
    }
    o += 2U + m[o + 1U];
  }

  return r;
}

static struct reply prv_last(void) {
  pbl_test_assert(s_num_tx > 0);
  return prv_reply(s_num_tx - 1);
}

// A message of a host, from @p ciaddr to the broadcast, with these options after the type
static void prv_send_raw(const uint8_t *mac, uint8_t type, uint32_t xid,
                         const struct pbl_net_ipv4_addr *ciaddr, const uint8_t *opts,
                         size_t opts_len, const struct pbl_net_ipv4_addr *giaddr) {
  static const struct pbl_net_ipv4_addr bcast = {{255, 255, 255, 255}};
  uint8_t f[600];
  size_t n = net_test_eth(f, s_bcast_mac, mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];
  uint8_t *udp = &ip[IP4_LEN];
  uint8_t *m = &udp[UDP_LEN];
  size_t o = OPTIONS;
  size_t udp_len;

  memset(ip, 0, IP4_LEN + UDP_LEN + 300U);
  m[0] = 1U;
  m[1] = 1U;
  m[2] = 6U;
  pbl_put_be32(xid, &m[4]);
  pbl_put_be16(0x8000U, &m[10]);
  memcpy(&m[12], ciaddr->b, 4);
  if (giaddr != nullptr) {
    memcpy(&m[24], giaddr->b, 4);
  }
  memcpy(&m[28], mac, 6);
  pbl_put_be32(0x63825363U, &m[236]);

  m[o++] = 53U;
  m[o++] = 1U;
  m[o++] = type;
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
  memcpy(&ip[12], ciaddr->b, 4);
  memcpy(&ip[16], bcast.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);
  pbl_put_be16(68U, &udp[0]);
  pbl_put_be16(67U, &udp[2]);
  pbl_put_be16((uint16_t)udp_len, &udp[4]);
  pbl_put_be16(pbl_net__ipv4_cksum(ciaddr, &bcast, PBL_NET__IP_PROTO_UDP, udp, udp_len), &udp[6]);

  net_test_rx(f, n + IP4_LEN + udp_len);
}

static void prv_send(const uint8_t *mac, uint8_t type, uint32_t xid,
                     const struct pbl_net_ipv4_addr *requested,
                     const struct pbl_net_ipv4_addr *server_id) {
  uint8_t opts[12];
  size_t n = 0U;

  if (requested != nullptr) {
    opts[n++] = 50U;
    opts[n++] = 4U;
    memcpy(&opts[n], requested->b, 4);
    n += 4U;
  }
  if (server_id != nullptr) {
    opts[n++] = 54U;
    opts[n++] = 4U;
    memcpy(&opts[n], server_id->b, 4);
    n += 4U;
  }
  prv_send_raw(mac, type, xid, &s_none, opts, n, nullptr);
}

// The host through to a lease: returns the address
static struct pbl_net_ipv4_addr prv_lease(const uint8_t *mac) {
  struct reply r;

  s_num_tx = 0;
  prv_send(mac, DISCOVER, 1U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 1);
  r = prv_last();
  pbl_test_assert_eq(r.type, OFFER);
  prv_send(mac, REQUEST, 1U, &r.yiaddr, &s_our_ip);
  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert_eq(prv_last().type, ACK);
  s_num_tx = 0;

  return r.yiaddr;
}

static bool prv_eq(const struct pbl_net_ipv4_addr *a, const struct pbl_net_ipv4_addr *b) {
  return memcmp(a->b, b->b, 4) == 0;
}

static void prv_start(size_t count) {
  pbl_test_assert_eq(
      pbl_net_dhcp_server_start(
          1, &(struct pbl_net_dhcp_server_params){.count = count, .lease_s = 600U, .router = true}),
      0);
}

PBL_TEST_SETUP(net_dhcp_server) {
  net_test_setup();
  pbl_net__arp_reset(&s_nif);
  pbl_net__icmpv4_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_net__dhcp_server_reset();
  pbl_test_assert_eq(pbl_net__random_init(), 0);
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = s_our_ip;
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
}

PBL_TEST_TEARDOWN(net_dhcp_server) {
  (void)pbl_net_dhcp_server_stop();
  pbl_net__arp_reset(&s_nif);
  net_test_assert_no_leak();
}

PBL_TEST(net_dhcp_server, offer_and_ack) {
  struct pbl_net_dhcp_lease leases[2];
  struct reply r;

  prv_start(4U);

  prv_send(s_host_a, DISCOVER, 0x1234U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 1);
  r = prv_last();
  pbl_test_assert_eq(r.type, OFFER);
  pbl_test_assert_eq(r.xid, 0x1234U);
  pbl_test_assert(prv_eq(&r.yiaddr, &s_first));
  pbl_test_assert(memcmp(r.chaddr, s_host_a, 6) == 0);
  // To the link broadcast: the host has no address yet
  pbl_test_assert_eq(r.dst.b[0], 255U);
  pbl_test_assert(memcmp(r.dst_mac, s_bcast_mac, 6) == 0);
  pbl_test_assert(prv_eq(&r.server_id, &s_our_ip));
  pbl_test_assert_eq(r.mask.b[2], 255U);
  pbl_test_assert_eq(r.mask.b[3], 0U);
  pbl_test_assert(r.has_router && prv_eq(&r.router, &s_our_ip));
  pbl_test_assert(!r.has_dns);
  pbl_test_assert(r.has_lease);
  pbl_test_assert_eq(r.lease_s, 600U);

  // Offered, not leased
  pbl_test_assert_eq(pbl_net_dhcp_server_get_leases(leases, 2U), 0U);

  prv_send(s_host_a, REQUEST, 0x1234U, &s_first, &s_our_ip);
  pbl_test_assert_eq(s_num_tx, 2);
  r = prv_last();
  pbl_test_assert_eq(r.type, ACK);
  pbl_test_assert(prv_eq(&r.yiaddr, &s_first));

  pbl_test_assert_eq(pbl_net_dhcp_server_get_leases(leases, 2U), 1U);
  pbl_test_assert(memcmp(leases[0].mac, s_host_a, 6) == 0);
  pbl_test_assert(prv_eq(&leases[0].addr, &s_first));
  pbl_test_assert_eq(leases[0].left_s, 600U);
}

PBL_TEST(net_dhcp_server, hosts_keep_their_address) {
  struct pbl_net_ipv4_addr a;

  prv_start(4U);

  a = prv_lease(s_host_a);
  pbl_test_assert(prv_eq(&a, &s_first));
  a = prv_lease(s_host_a);
  pbl_test_assert(prv_eq(&a, &s_first));
  a = prv_lease(s_host_b);
  pbl_test_assert(prv_eq(&a, &s_second));

  // Expired, the address is still the host's while nobody else took it
  s_now_ms += 601000U;
  a = prv_lease(s_host_b);
  pbl_test_assert(prv_eq(&a, &s_second));
}

PBL_TEST(net_dhcp_server, pool_runs_out) {
  struct pbl_net_ipv4_addr a;

  prv_start(1U);
  a = prv_lease(s_host_a);
  pbl_test_assert(prv_eq(&a, &s_first));

  prv_send(s_host_b, DISCOVER, 2U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 0);

  // Once the lease runs out, another host can have the address
  s_now_ms += 601000U;
  a = prv_lease(s_host_b);
  pbl_test_assert(prv_eq(&a, &s_first));
}

PBL_TEST(net_dhcp_server, offer_held_for_the_host) {
  prv_start(1U);

  prv_send(s_host_a, DISCOVER, 1U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 1);
  prv_send(s_host_b, DISCOVER, 2U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 1);

  // The host took the offer of another server: ours goes
  prv_send(s_host_a, REQUEST, 1U, &s_first, &s_other_server);
  pbl_test_assert_eq(s_num_tx, 1);
  prv_send(s_host_b, DISCOVER, 2U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert_eq(prv_last().type, OFFER);
}

PBL_TEST(net_dhcp_server, requested_address) {
  struct reply r;

  prv_start(4U);

  prv_send(s_host_a, DISCOVER, 1U, &s_second, nullptr);
  r = prv_last();
  pbl_test_assert_eq(r.type, OFFER);
  pbl_test_assert(prv_eq(&r.yiaddr, &s_second));
}

PBL_TEST(net_dhcp_server, nak) {
  struct pbl_net_ipv4_addr a;
  struct reply r;

  prv_start(4U);
  a = prv_lease(s_host_a);

  // Rebooting with the address of another host
  prv_send(s_host_b, REQUEST, 3U, &a, nullptr);
  pbl_test_assert_eq(s_num_tx, 1);
  r = prv_last();
  pbl_test_assert_eq(r.type, NAK);
  pbl_test_assert_eq(r.yiaddr.b[0], 0U);
  pbl_test_assert_eq(r.dst.b[0], 255U);
  pbl_test_assert(!r.has_lease);

  // With one of another network: not ours to answer
  prv_send(s_host_b, REQUEST, 4U, &(struct pbl_net_ipv4_addr){{10, 0, 0, 5}}, nullptr);
  pbl_test_assert_eq(s_num_tx, 1);

  // With one of our link outside the pool
  prv_send(s_host_b, REQUEST, 5U, &(struct pbl_net_ipv4_addr){{192, 168, 4, 100}}, nullptr);
  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert_eq(prv_last().type, NAK);

  // Rebooting with its own
  prv_send(s_host_a, REQUEST, 6U, &a, nullptr);
  pbl_test_assert_eq(prv_last().type, ACK);
}

PBL_TEST(net_dhcp_server, release_and_decline) {
  struct pbl_net_dhcp_lease leases[2];
  struct pbl_net_ipv4_addr a;

  prv_start(2U);
  a = prv_lease(s_host_a);

  prv_send_raw(
      s_host_a, RELEASE, 7U, &a,
      (const uint8_t[]){54U, 4U, s_our_ip.b[0], s_our_ip.b[1], s_our_ip.b[2], s_our_ip.b[3]}, 6U,
      nullptr);
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(pbl_net_dhcp_server_get_leases(leases, 2U), 0U);

  // The host found the address in use: it is left aside
  a = prv_lease(s_host_a);
  pbl_test_assert(prv_eq(&a, &s_first));
  prv_send(s_host_a, DECLINE, 8U, &a, &s_our_ip);
  a = prv_lease(s_host_a);
  pbl_test_assert(prv_eq(&a, &s_second));
  prv_send(s_host_b, DISCOVER, 9U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_dhcp_server, one_address_a_host) {
  const struct pbl_net_ipv4_addr other = {
    {s_first.b[0], s_first.b[1], s_first.b[2], (uint8_t)(s_first.b[3] + 1U)}
  };
  struct pbl_net_dhcp_lease leases[2];
  struct pbl_net_ipv4_addr a;

  prv_start(2U);
  a = prv_lease(s_host_a);
  pbl_test_assert(prv_eq(&a, &s_first));

  // Asking for another one, as after a restart, gives the first one back
  prv_send(s_host_a, REQUEST, 2U, &other, nullptr);
  pbl_test_assert_eq(prv_last().type, ACK);
  pbl_test_assert_eq(pbl_net_dhcp_server_get_leases(leases, 2U), 1U);
  pbl_test_assert(prv_eq(&leases[0].addr, &other));

  a = prv_lease(s_host_b);
  pbl_test_assert(prv_eq(&a, &s_first));
}

PBL_TEST(net_dhcp_server, silent_after_the_address_changed) {
  prv_start(4U);

  s_nif.ipv4_addr.b[2] ^= 1U;
  prv_send(s_host_a, DISCOVER, 1U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 0);

  // One of those leased
  s_nif.ipv4_addr = s_first;
  prv_send(s_host_a, DISCOVER, 1U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 0);

  s_nif.ipv4_addr = s_our_ip;
  prv_send(s_host_a, DISCOVER, 1U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 1);
}

PBL_TEST(net_dhcp_server, inform) {
  const struct pbl_net_ipv4_addr host = {{192, 168, 4, 100}};
  struct reply r;

  prv_start(4U);

  prv_send_raw(s_host_a, INFORM, 10U, &host, nullptr, 0U, nullptr);
  // To the host's address, once resolved
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_get_be16(&s_tx[0][12]), PBL_NET__ETHERTYPE_ARP);
  {
    uint8_t f[64];
    size_t n = net_test_eth(f, s_our_mac, s_host_a, PBL_NET__ETHERTYPE_ARP);
    uint8_t *arp = &f[n];

    pbl_put_be16(1U, &arp[0]);
    pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &arp[2]);
    arp[4] = 6U;
    arp[5] = 4U;
    pbl_put_be16(2U, &arp[6]);
    memcpy(&arp[8], s_host_a, 6);
    memcpy(&arp[14], host.b, 4);
    memcpy(&arp[18], s_our_mac, 6);
    memcpy(&arp[24], s_our_ip.b, 4);
    net_test_rx(f, n + 28U);
  }
  pbl_test_assert_eq(s_num_tx, 2);
  r = prv_last();
  pbl_test_assert_eq(r.type, ACK);
  pbl_test_assert(prv_eq(&r.dst, &host));
  pbl_test_assert(memcmp(r.dst_mac, s_host_a, 6) == 0);
  pbl_test_assert_eq(r.yiaddr.b[0], 0U);
  pbl_test_assert(!r.has_lease);
  pbl_test_assert(r.has_router);
}

PBL_TEST(net_dhcp_server, ignored) {
  prv_start(4U);

  // Relayed
  prv_send_raw(s_host_a, DISCOVER, 1U, &s_none, nullptr, 0U,
               &(struct pbl_net_ipv4_addr){{10, 0, 0, 1}});
  pbl_test_assert_eq(s_num_tx, 0);

  // Without a message type
  prv_send_raw(s_host_a, 0U, 1U, &s_none, nullptr, 0U, nullptr);
  pbl_test_assert_eq(s_num_tx, 0);

  // Stopped
  pbl_test_assert_eq(pbl_net_dhcp_server_stop(), 0);
  prv_send(s_host_a, DISCOVER, 1U, nullptr, nullptr);
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(pbl_net_dhcp_server_stop(), -EALREADY);
}

PBL_TEST(net_dhcp_server, start_checks) {
  struct pbl_net_dhcp_server_params p = {0};

  // Our own address in the pool, outside the prefix, the broadcast, too many
  p.first = (struct pbl_net_ipv4_addr){{192, 168, 4, 0}};
  p.count = 4U;
  pbl_test_assert_eq(pbl_net_dhcp_server_start(1, &p), -EINVAL);
  p.first = (struct pbl_net_ipv4_addr){{192, 168, 5, 2}};
  pbl_test_assert_eq(pbl_net_dhcp_server_start(1, &p), -EINVAL);
  p.first = (struct pbl_net_ipv4_addr){{192, 168, 4, 252}};
  pbl_test_assert_eq(pbl_net_dhcp_server_start(1, &p), -EINVAL);
  p.first = s_first;
  p.count = CONFIG_NET_DHCP_SERVER_LEASES + 1U;
  pbl_test_assert_eq(pbl_net_dhcp_server_start(1, &p), -EINVAL);
  pbl_test_assert_eq(pbl_net_dhcp_server_start(2, &p), -ENODEV);

  p.count = 0U;
  pbl_test_assert_eq(pbl_net_dhcp_server_start(1, &p), 0);
  pbl_test_assert_eq(pbl_net_dhcp_server_start(1, &p), -EALREADY);
  pbl_test_assert_eq(pbl_net_dhcp_server_stop(), 0);

  s_nif.ipv4_set = false;
  pbl_test_assert_eq(pbl_net_dhcp_server_start(1, &p), -EADDRNOTAVAIL);
}
