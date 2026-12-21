/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/mdns.h>
#include <pbl/net/socket.h>
#include <pbl/util/byteorder.h>

#define ETH_LEN 14U
#define IP4_LEN 20U
#define IP6_LEN 40U
#define UDP_LEN 8U
#define PORT    5353U
#define HDR_LEN 12U
#define T_A     1U
#define T_PTR   12U
#define T_TXT   16U
#define T_AAAA  28U
#define T_SRV   33U
#define T_NSEC  47U
#define T_ANY   255U
#define TOP     0x8000U

static const struct pbl_net_ipv4_addr s_our_ip = {{192, 168, 1, 10}};
static const struct pbl_net_ipv4_addr s_peer_ip = {{192, 168, 1, 20}};
static const struct pbl_net_ipv4_addr s_group4 = {{224, 0, 0, 251}};
static const struct pbl_net_ipv6_addr s_peer_ll = {
  {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02}
};
static const struct pbl_net_ipv6_addr s_group6 = {
  {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFB}
};

static const char *const s_txt[] = {"path=/", "v=1"};
static const struct pbl_net_mdns_service s_http = {
  .instance = "My Device",
  .type = "_http._tcp",
  .port = 80U,
  .txt = s_txt,
  .n_txt = 2U,
};

static struct pbl_net_ipv6_addr s_ll;
static int s_kicks;

void pbl_net__mdns_kick(void) {
  s_kicks++;
}

/* Messages */

struct w {
  uint8_t b[1024];
  size_t len;
};

static void prv_hdr(struct w *w, uint16_t id, uint16_t flags, uint16_t qd, uint16_t an, uint16_t ns,
                    uint16_t ar) {
  memset(w->b, 0, HDR_LEN);
  pbl_put_be16(id, &w->b[0]);
  pbl_put_be16(flags, &w->b[2]);
  pbl_put_be16(qd, &w->b[4]);
  pbl_put_be16(an, &w->b[6]);
  pbl_put_be16(ns, &w->b[8]);
  pbl_put_be16(ar, &w->b[10]);
  w->len = HDR_LEN;
}

// A name from labels split at dots, an instance label given apart when not null
static size_t prv_name(uint8_t *out, const char *inst, const char *dotted) {
  size_t n = 0U;
  const char *s = dotted;

  if (inst != nullptr) {
    out[n++] = (uint8_t)strlen(inst);
    memcpy(&out[n], inst, strlen(inst));
    n += strlen(inst);
  }
  while (*s != '\0') {
    const char *dot = strchr(s, '.');
    size_t l = dot != nullptr ? (size_t)(dot - s) : strlen(s);

    out[n++] = (uint8_t)l;
    memcpy(&out[n], s, l);
    n += l;
    s += l + (dot != nullptr ? 1U : 0U);
  }
  out[n++] = 0U;

  return n;
}

static void prv_q(struct w *w, const char *name, uint16_t type, uint16_t cls) {
  w->len += prv_name(&w->b[w->len], nullptr, name);
  pbl_put_be16(type, &w->b[w->len]);
  pbl_put_be16(cls, &w->b[w->len + 2U]);
  w->len += 4U;
}

static void prv_rr(struct w *w, const char *name, uint16_t type, uint16_t cls, uint32_t ttl,
                   const void *rd, size_t rd_len) {
  w->len += prv_name(&w->b[w->len], nullptr, name);
  pbl_put_be16(type, &w->b[w->len]);
  pbl_put_be16(cls, &w->b[w->len + 2U]);
  pbl_put_be32(ttl, &w->b[w->len + 4U]);
  pbl_put_be16((uint16_t)rd_len, &w->b[w->len + 8U]);
  memcpy(&w->b[w->len + 10U], rd, rd_len);
  w->len += 10U + rd_len;
}

static void prv_rx4(const struct w *w, uint16_t sport, const struct pbl_net_ipv4_addr *dst) {
  uint8_t f[1100];
  uint8_t mac[6];
  size_t n;
  uint8_t *ip, *udp;

  pbl_net__ipv4_mcast_mac(&s_group4, mac);
  n = net_test_eth(f, pbl_net__ipv4_is_mcast(dst) ? mac : s_our_mac, s_peer_mac,
                   PBL_NET__ETHERTYPE_IPV4);
  ip = &f[n];
  udp = &ip[IP4_LEN];
  memset(ip, 0, IP4_LEN + UDP_LEN);
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(IP4_LEN + UDP_LEN + w->len), &ip[2]);
  ip[8] = 255U;
  ip[9] = PBL_NET__IP_PROTO_UDP;
  memcpy(&ip[12], s_peer_ip.b, 4);
  memcpy(&ip[16], dst->b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);
  pbl_put_be16(sport, &udp[0]);
  pbl_put_be16(PORT, &udp[2]);
  pbl_put_be16((uint16_t)(UDP_LEN + w->len), &udp[4]);
  memcpy(&udp[UDP_LEN], w->b, w->len);
  pbl_put_be16(pbl_net__ipv4_cksum(&s_peer_ip, dst, PBL_NET__IP_PROTO_UDP, udp, UDP_LEN + w->len),
               &udp[6]);
  net_test_rx(f, n + IP4_LEN + UDP_LEN + w->len);
}

static void prv_rx6(const struct w *w) {
  uint8_t f[1100];
  size_t n = net_test_eth(f, (const uint8_t[6]){0x33, 0x33, 0, 0, 0, 0xFB}, s_peer_mac,
                          PBL_NET__ETHERTYPE_IPV6);
  uint8_t *ip = &f[n];
  uint8_t *udp = &ip[IP6_LEN];

  pbl_put_be32(0x60000000U, ip);
  pbl_put_be16((uint16_t)(UDP_LEN + w->len), &ip[4]);
  ip[6] = PBL_NET__IP_PROTO_UDP;
  ip[7] = 255U;
  memcpy(&ip[8], s_peer_ll.b, 16);
  memcpy(&ip[24], s_group6.b, 16);
  pbl_put_be16(PORT, &udp[0]);
  pbl_put_be16(PORT, &udp[2]);
  pbl_put_be16((uint16_t)(UDP_LEN + w->len), &udp[4]);
  pbl_put_be16(0U, &udp[6]);
  memcpy(&udp[UDP_LEN], w->b, w->len);
  pbl_put_be16(
      pbl_net__ipv6_cksum(&s_peer_ll, &s_group6, PBL_NET__IP_PROTO_UDP, udp, UDP_LEN + w->len),
      &udp[6]);
  net_test_rx(f, n + IP6_LEN + UDP_LEN + w->len);
}

// The mDNS message of sent frame @p i, checked to come from the port with a TTL of 255; its UDP
// destination port into @p dport
static int prv_n(void);

static const uint8_t *prv_sent(int i, bool *v6, uint16_t *dport, size_t *len) {
  const uint8_t *f;
  const uint8_t *udp;

  pbl_test_assert(i < prv_n());
  f = s_tx[i];

  *v6 = pbl_get_be16(&f[12]) == PBL_NET__ETHERTYPE_IPV6;
  if (*v6) {
    pbl_test_assert_eq(f[ETH_LEN + 7], 255);
    udp = &f[ETH_LEN + IP6_LEN];
  } else {
    pbl_test_assert_eq(f[ETH_LEN + 8], 255);
    udp = &f[ETH_LEN + IP4_LEN];
  }
  pbl_test_assert_eq(pbl_get_be16(&udp[0]), PORT);
  if (dport != nullptr) {
    *dport = pbl_get_be16(&udp[2]);
  }
  *len = pbl_get_be16(&udp[4]) - UDP_LEN;

  return &udp[UDP_LEN];
}

struct rec {
  char name[256];
  uint16_t type;
  uint16_t cls;
  uint32_t ttl;
  const uint8_t *rd;
  uint16_t rd_len;
};

// Reads an uncompressed name as dotted text
static size_t prv_read_name(const uint8_t *p, char *out) {
  size_t n = 0U;
  size_t o = 0U;

  while (p[n] != 0U) {
    if (o != 0U) {
      out[o++] = '.';
    }
    memcpy(&out[o], &p[n + 1U], p[n]);
    o += p[n];
    n += 1U + p[n];
  }
  out[o] = '\0';

  return n + 1U;
}

// The records of message @p m, questions skipped, into @p recs; their number
static size_t prv_parse(const uint8_t *m, struct rec *recs, size_t max, uint16_t counts[4]) {
  size_t off = HDR_LEN;
  size_t n = 0U;
  char name[256];

  for (size_t i = 0U; i < 4U; i++) {
    counts[i] = pbl_get_be16(&m[4U + 2U * i]);
  }
  for (size_t i = 0U; i < counts[0]; i++) {
    off += prv_read_name(&m[off], name) + 4U;
  }
  for (size_t i = 0U; i < (size_t)counts[1] + counts[2] + counts[3]; i++) {
    struct rec *r = &recs[n];

    pbl_test_assert(n < max);
    off += prv_read_name(&m[off], r->name);
    r->type = pbl_get_be16(&m[off]);
    r->cls = pbl_get_be16(&m[off + 2U]);
    r->ttl = pbl_get_be32(&m[off + 4U]);
    r->rd_len = pbl_get_be16(&m[off + 8U]);
    r->rd = &m[off + 10U];
    off += 10U + r->rd_len;
    n++;
  }

  return n;
}

static const struct rec *prv_find(const struct rec *recs, size_t n, const char *name,
                                  uint16_t type) {
  for (size_t i = 0U; i < n; i++) {
    if (strcmp(recs[i].name, name) == 0 && recs[i].type == type) {
      return &recs[i];
    }
  }
  return nullptr;
}

// Keeps the frames sent from the mDNS port, IGMP, MLD and ARP dropped: their number
static int prv_n(void) {
  int n = 0;

  for (int i = 0; i < s_num_tx; i++) {
    const uint8_t *f = s_tx[i];
    uint16_t type = pbl_get_be16(&f[12]);
    const uint8_t *udp = nullptr;

    if (type == PBL_NET__ETHERTYPE_IPV4 && f[ETH_LEN + 9] == PBL_NET__IP_PROTO_UDP) {
      udp = &f[ETH_LEN + (f[ETH_LEN] & 0x0FU) * 4U];
    } else if (type == PBL_NET__ETHERTYPE_IPV6 && f[ETH_LEN + 6] == PBL_NET__IP_PROTO_UDP) {
      udp = &f[ETH_LEN + IP6_LEN];
    }
    if (udp != nullptr && pbl_get_be16(udp) == PORT) {
      memmove(s_tx[n], f, s_tx_len[i]);
      s_tx_len[n] = s_tx_len[i];
      n++;
    }
  }
  s_num_tx = n;

  return n;
}

/* Setup */

static void prv_tick(uint64_t ms) {
  s_now_ms += ms;
  pbl_net__nd_tick(&s_nif);
  (void)pbl_net__mdns_tick();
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
  s_num_tx = 0;
}

// The link-local address usable, the peer resolved over both families
static void prv_ready(void) {
  pbl_net__ipv6_link_up(&s_nif);
  s_now_ms += 0U;
  pbl_net__nd_tick(&s_nif);
  s_now_ms += 1000U;
  pbl_net__nd_tick(&s_nif);
  s_ll = s_nif.ipv6_addrs[0].addr;
  s_now_ms += 4000U;
  pbl_net__nd_tick(&s_nif);
  s_now_ms += 4000U;
  pbl_net__nd_tick(&s_nif);
  pbl_test_assert_eq(s_nif.ipv6_addrs[0].state, PBL_NET__IPV6_ADDR_PREFERRED);
  pbl_net__arp_reset(&s_nif);
  s_num_tx = 0;
}

// Started, probed and announced
static void prv_announced(void) {
  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), 0);
  for (int i = 0; i < 12; i++) {
    prv_tick(250U);
  }
  s_num_tx = 0;
}

// A query of @p name for @p type, multicast from the port over IPv4
static void prv_query4(const char *name, uint16_t type) {
  struct w w;

  prv_hdr(&w, 0U, 0U, 1U, 0U, 0U, 0U);
  prv_q(&w, name, type, 1U);
  prv_rx4(&w, PORT, &s_group4);
}

PBL_TEST_SETUP(net_mdns) {
  net_test_setup();
  pbl_net__arp_reset(&s_nif);
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__sock_reset();
  pbl_net__mdns_reset();
  pbl_test_assert_eq(pbl_net__random_init(), 0);
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = s_our_ip;
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
  s_kicks = 0;
  prv_ready();
}

/* Tests */

PBL_TEST(net_mdns, probes_then_announces) {
  struct rec recs[8];
  uint16_t counts[4];
  uint16_t dport;
  size_t len, n;
  bool v6;
  const uint8_t *m;
  char name[256];

  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), 0);
  pbl_test_assert(s_kicks > 0);
  pbl_test_assert(pbl_net__mcast_joined4(&s_nif, &s_group4));
  pbl_test_assert(pbl_net__mcast_joined6(&s_nif, &s_group6));

  // Three probes, 250 ms apart, over both families
  for (int i = 0; i < 3; i++) {
    s_num_tx = 0;
    prv_tick(250U);
    pbl_test_assert_eq(prv_n(), 2);
    m = prv_sent(0, &v6, &dport, &len);
    pbl_test_assert(!v6 && dport == PORT);
    pbl_test_assert(memcmp(&s_tx[0][ETH_LEN + 16], s_group4.b, 4) == 0);
    m = prv_sent(1, &v6, &dport, &len);
    pbl_test_assert(v6);
    pbl_test_assert(memcmp(&s_tx[1][ETH_LEN + 24], s_group6.b, 16) == 0);

    n = prv_parse(m, recs, 8U, counts);
    pbl_test_assert_eq(pbl_get_be16(&m[2]), 0);
    pbl_test_assert_eq(counts[0], 1);
    prv_read_name(&m[HDR_LEN], name);
    pbl_test_assert_str_eq(name, "pebble.local");
    pbl_test_assert_eq(pbl_get_be16(&m[HDR_LEN + 14U]), T_ANY);
    pbl_test_assert_eq(pbl_get_be16(&m[HDR_LEN + 16U]), 1U | TOP);
    // The records proposed, in the authority section
    pbl_test_assert_eq(counts[2], 2);
    pbl_test_assert(prv_find(recs, n, "pebble.local", T_A) != nullptr);
    pbl_test_assert(memcmp(prv_find(recs, n, "pebble.local", T_A)->rd, s_our_ip.b, 4) == 0);
    pbl_test_assert(memcmp(prv_find(recs, n, "pebble.local", T_AAAA)->rd, s_ll.b, 16) == 0);
  }

  // Then two announcements, a second apart, the records flushing caches
  s_num_tx = 0;
  prv_tick(250U);
  pbl_test_assert_eq(prv_n(), 2);
  m = prv_sent(0, &v6, nullptr, &len);
  n = prv_parse(m, recs, 8U, counts);
  pbl_test_assert_eq(pbl_get_be16(&m[2]), 0x8400);
  pbl_test_assert_eq(counts[1], 2);
  pbl_test_assert_eq(prv_find(recs, n, "pebble.local", T_A)->cls, 1U | TOP);
  pbl_test_assert_eq(prv_find(recs, n, "pebble.local", T_A)->ttl, 120);
  prv_tick(500U);
  pbl_test_assert_eq(prv_n(), 2);
  prv_tick(500U);
  pbl_test_assert_eq(prv_n(), 4);
  for (int i = 0; i < 8; i++) {
    prv_tick(500U);
  }
  pbl_test_assert_eq(prv_n(), 4);
}

PBL_TEST(net_mdns, not_before_an_address) {
  s_nif.ipv4_set = false;
  pbl_net__ipv6_link_up(&s_nif);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), 0);
  // Nothing to run until one comes
  s_now_ms += 1000U;
  pbl_test_assert(pbl_net__mdns_tick() == UINT32_MAX);
  pbl_test_assert_eq(prv_n(), 0);

  // Probed once there is one to send from
  s_nif.ipv4_set = true;
  s_now_ms += 1000U;
  pbl_test_assert_eq(pbl_net__mdns_tick(), 250U);
  pbl_test_assert_eq(prv_n(), 1);
}

PBL_TEST(net_mdns, answers) {
  struct rec recs[8];
  uint16_t counts[4];
  size_t len, n;
  bool v6;
  const uint8_t *m;

  prv_announced();

  // Multicast to the group it came on, with the other family's address as additional
  prv_query4("PEBBLE.local", T_A);
  pbl_test_assert_eq(prv_n(), 1);
  m = prv_sent(0, &v6, nullptr, &len);
  pbl_test_assert(!v6);
  pbl_test_assert(memcmp(&s_tx[0][ETH_LEN + 16], s_group4.b, 4) == 0);
  n = prv_parse(m, recs, 8U, counts);
  pbl_test_assert_eq(counts[0], 0);
  pbl_test_assert_eq(counts[1], 1);
  pbl_test_assert_eq(counts[3], 1);
  pbl_test_assert(prv_find(recs, n, "pebble.local", T_A) == &recs[0]);
  pbl_test_assert(prv_find(recs, n, "pebble.local", T_AAAA) == &recs[1]);

  // Not again within a second
  prv_query4("pebble.local", T_A);
  pbl_test_assert_eq(prv_n(), 1);
  s_now_ms += 1000U;
  prv_query4("pebble.local", T_ANY);
  pbl_test_assert_eq(prv_n(), 2);
  n = prv_parse(prv_sent(1, &v6, nullptr, &len), recs, 8U, counts);
  pbl_test_assert_eq(counts[1], 2);

  // Over IPv6 to its group
  s_now_ms += 1000U;
  struct w w;

  prv_hdr(&w, 0U, 0U, 1U, 0U, 0U, 0U);
  prv_q(&w, "pebble.local", T_AAAA, 1U);
  prv_rx6(&w);
  pbl_test_assert_eq(prv_n(), 3);
  m = prv_sent(2, &v6, nullptr, &len);
  pbl_test_assert(v6);
  pbl_test_assert(memcmp(&s_tx[2][ETH_LEN + 24], s_group6.b, 16) == 0);

  // Others' names are not answered, nor are messages that do not parse
  s_now_ms += 1000U;
  prv_query4("other.local", T_A);
  w.len = HDR_LEN + 3U;
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 3);
  net_test_assert_no_leak();
}

PBL_TEST(net_mdns, many_questions) {
  struct rec recs[8];
  uint16_t counts[4];
  size_t len, n;
  struct w w;
  bool v6;

  prv_announced();

  // More questions than are kept: the first ones are answered, the rest left
  prv_hdr(&w, 0U, 0U, 12U, 0U, 0U, 0U);
  prv_q(&w, "pebble.local", T_A, 1U);
  for (int i = 0; i < 11; i++) {
    prv_q(&w, "_adisk._tcp.local", T_PTR, 1U);
  }
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 1);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 8U, counts);
  pbl_test_assert(prv_find(recs, n, "pebble.local", T_A) == &recs[0]);
  net_test_assert_no_leak();
}

PBL_TEST(net_mdns, unicast_answers) {
  struct rec recs[8];
  uint16_t counts[4];
  uint16_t dport;
  size_t len, n;
  bool v6;
  const uint8_t *m;
  struct w w;

  prv_announced();
  prv_learn_peer4();

  // Asked for a unicast response: to the querier, at the port
  prv_hdr(&w, 0U, 0U, 1U, 0U, 0U, 0U);
  prv_q(&w, "pebble.local", T_A, 1U | TOP);
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 1);
  m = prv_sent(0, &v6, &dport, &len);
  pbl_test_assert_eq(dport, PORT);
  pbl_test_assert(memcmp(&s_tx[0][ETH_LEN + 16], s_peer_ip.b, 4) == 0);

  // A legacy querier, from another port: its ID and question back, short TTLs, no cache flush
  prv_hdr(&w, 0xBEEFU, 0U, 1U, 0U, 0U, 0U);
  prv_q(&w, "pebble.local", T_A, 1U);
  prv_rx4(&w, 40000U, &s_group4);
  pbl_test_assert_eq(prv_n(), 2);
  m = prv_sent(1, &v6, &dport, &len);
  pbl_test_assert_eq(dport, 40000);
  pbl_test_assert(memcmp(&s_tx[1][ETH_LEN + 16], s_peer_ip.b, 4) == 0);
  pbl_test_assert_eq(pbl_get_be16(&m[0]), 0xBEEF);
  n = prv_parse(m, recs, 8U, counts);
  pbl_test_assert_eq(counts[0], 1);
  pbl_test_assert_eq(prv_find(recs, n, "pebble.local", T_A)->ttl, 10);
  pbl_test_assert_eq(prv_find(recs, n, "pebble.local", T_A)->cls, 1);

  // From off the link: not answered
  prv_hdr(&w, 0U, 0U, 1U, 0U, 0U, 0U);
  prv_q(&w, "pebble.local", T_A, 1U | TOP);
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 255}};
  prv_rx4(&w, PORT, &s_our_ip);
  pbl_test_assert_eq(prv_n(), 2);
}

PBL_TEST(net_mdns, known_answers) {
  struct w w;

  prv_announced();

  // Known with most of its TTL left: not sent again
  prv_hdr(&w, 0U, 0U, 1U, 1U, 0U, 0U);
  prv_q(&w, "pebble.local", T_A, 1U);
  prv_rr(&w, "pebble.local", T_A, 1U, 100U, s_our_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 0);

  // Below half of it, or with other data: sent
  prv_hdr(&w, 0U, 0U, 1U, 1U, 0U, 0U);
  prv_q(&w, "pebble.local", T_A, 1U);
  prv_rr(&w, "pebble.local", T_A, 1U, 59U, s_our_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 1);
  s_now_ms += 1000U;
  prv_hdr(&w, 0U, 0U, 1U, 1U, 0U, 0U);
  prv_q(&w, "pebble.local", T_A, 1U);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, s_peer_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 2);
}

PBL_TEST(net_mdns, nsec) {
  struct rec recs[8];
  uint16_t counts[4];
  size_t len, n;
  bool v6;
  const struct rec *r;

  prv_announced();

  // A type the host does not have: the ones it has, so the querier stops asking
  prv_query4("pebble.local", 65U);
  pbl_test_assert_eq(prv_n(), 1);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 8U, counts);
  r = prv_find(recs, n, "pebble.local", T_NSEC);
  pbl_test_assert(r != nullptr);
  pbl_test_assert_eq(r->rd_len, 14U + 2U + 4U);
  pbl_test_assert(memcmp(&r->rd[14], (const uint8_t[]){0, 4, 0x40, 0, 0, 0x08}, 6) == 0);
}

PBL_TEST(net_mdns, services) {
  struct rec recs[12];
  uint16_t counts[4];
  size_t len, n;
  bool v6;
  const struct rec *r;
  char name[256];

  pbl_test_assert_eq(pbl_net_mdns_add_service(&s_http), 0);
  prv_announced();

  // Browsing: the instance, with what resolving it needs
  prv_query4("_http._tcp.local", T_PTR);
  pbl_test_assert_eq(prv_n(), 1);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 12U, counts);
  pbl_test_assert_eq(counts[1], 1);
  r = prv_find(recs, n, "_http._tcp.local", T_PTR);
  pbl_test_assert(r != nullptr && r->ttl == 4500U && r->cls == 1U);
  prv_read_name(r->rd, name);
  pbl_test_assert_str_eq(name, "My Device._http._tcp.local");
  r = prv_find(recs, n, "My Device._http._tcp.local", T_SRV);
  pbl_test_assert(r != nullptr && r->cls == (1U | TOP));
  pbl_test_assert_eq(pbl_get_be16(&r->rd[4]), 80);
  prv_read_name(&r->rd[6], name);
  pbl_test_assert_str_eq(name, "pebble.local");
  r = prv_find(recs, n, "My Device._http._tcp.local", T_TXT);
  pbl_test_assert(r != nullptr && r->rd_len == 11U);
  pbl_test_assert(memcmp(r->rd, "\x06path=/\x03v=1", 11) == 0);
  pbl_test_assert(prv_find(recs, n, "pebble.local", T_A) != nullptr);
  pbl_test_assert(prv_find(recs, n, "pebble.local", T_AAAA) != nullptr);

  // Service types
  prv_query4("_services._dns-sd._udp.local", T_PTR);
  pbl_test_assert_eq(prv_n(), 2);
  n = prv_parse(prv_sent(1, &v6, nullptr, &len), recs, 12U, counts);
  prv_read_name(prv_find(recs, n, "_services._dns-sd._udp.local", T_PTR)->rd, name);
  pbl_test_assert_str_eq(name, "_http._tcp.local");

  // Gone: goodbyes for its records, none for the host's
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_mdns_remove_service(&s_http), 0);
  pbl_test_assert_eq(prv_n(), 2);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 12U, counts);
  pbl_test_assert_eq(n, 4);
  for (size_t i = 0U; i < n; i++) {
    pbl_test_assert_eq(recs[i].ttl, 0);
  }
  pbl_test_assert(prv_find(recs, n, "pebble.local", T_A) == nullptr);
}

PBL_TEST(net_mdns, known_ptr_compressed) {
  struct w w;
  size_t q;

  pbl_test_assert_eq(pbl_net_mdns_add_service(&s_http), 0);
  prv_announced();

  // The browser has it, its data pointing into the question
  prv_hdr(&w, 0U, 0U, 1U, 1U, 0U, 0U);
  q = w.len;
  prv_q(&w, "_http._tcp.local", T_PTR, 1U);
  memcpy(&w.b[w.len], (const uint8_t[]){0xC0, (uint8_t)q}, 2);
  w.len += 2U;
  pbl_put_be16(T_PTR, &w.b[w.len]);
  pbl_put_be16(1U, &w.b[w.len + 2U]);
  pbl_put_be32(4500U, &w.b[w.len + 4U]);
  pbl_put_be16(12U, &w.b[w.len + 8U]);
  memcpy(&w.b[w.len + 10U], "\x09My Device\xC0", 11);
  w.b[w.len + 21U] = (uint8_t)q;
  w.len += 22U;
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 0);
}

PBL_TEST(net_mdns, conflict_while_probing) {
  char host[64];
  char name[256];
  bool v6;
  size_t len;
  struct w w;

  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), 0);
  prv_tick(250U);

  // Another host has the name: the next one is probed
  prv_hdr(&w, 0U, 0x8400U, 0U, 1U, 0U, 0U);
  prv_rr(&w, "pebble.local", T_A, 1U | TOP, 120U, s_peer_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(pbl_net_mdns_get_host(host, sizeof(host)), 0);
  pbl_test_assert_str_eq(host, "pebble-2");
  pbl_test_assert_eq(pbl_net_mdns_get_host(host, 8U), -ENOSPC);

  s_num_tx = 0;
  prv_tick(0U);
  prv_read_name(&prv_sent(0, &v6, nullptr, &len)[HDR_LEN], name);
  pbl_test_assert_str_eq(name, "pebble-2.local");
}

PBL_TEST(net_mdns, conflict_after_announcing) {
  char host[64];
  bool v6;
  size_t len;
  struct w w;

  prv_announced();

  // Our own data: no conflict
  prv_hdr(&w, 0U, 0x8400U, 0U, 1U, 0U, 0U);
  prv_rr(&w, "pebble.local", T_A, 1U | TOP, 120U, s_our_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(pbl_net_mdns_get_host(host, sizeof(host)), 0);
  pbl_test_assert_str_eq(host, "pebble");

  // Nor from a port that is not mDNS's
  prv_hdr(&w, 0U, 0x8400U, 0U, 1U, 0U, 0U);
  prv_rr(&w, "pebble.local", T_A, 1U | TOP, 120U, s_peer_ip.b, 4U);
  prv_rx4(&w, 40000U, &s_group4);
  pbl_test_assert_eq(pbl_net_mdns_get_host(host, sizeof(host)), 0);
  pbl_test_assert_str_eq(host, "pebble");

  // Other data for a unique record of ours: the name is kept, and probed again
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(pbl_net_mdns_get_host(host, sizeof(host)), 0);
  pbl_test_assert_str_eq(host, "pebble");
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net__mdns_tick(), 250U);
  pbl_test_assert_eq(prv_n(), 2);
  pbl_test_assert_eq(pbl_get_be16(&prv_sent(0, &v6, nullptr, &len)[2]), 0U);

  // Given up once the probe is answered
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(pbl_net_mdns_get_host(host, sizeof(host)), 0);
  pbl_test_assert_str_eq(host, "pebble-2");
}

PBL_TEST(net_mdns, kept_if_not_defended) {
  char host[64];
  struct w w;

  prv_announced();
  pbl_test_assert(pbl_net__mdns_tick() == UINT32_MAX);

  // A stale response costs a probe, not the name
  prv_hdr(&w, 0U, 0x8400U, 0U, 1U, 0U, 0U);
  prv_rr(&w, "pebble.local", T_A, 1U | TOP, 120U, s_peer_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  for (int i = 0; i < 12; i++) {
    prv_tick(250U);
  }
  pbl_test_assert_eq(prv_n(), 10);
  pbl_test_assert(pbl_net__mdns_tick() == UINT32_MAX);
  pbl_test_assert_eq(pbl_net_mdns_get_host(host, sizeof(host)), 0);
  pbl_test_assert_str_eq(host, "pebble");
}

PBL_TEST(net_mdns, service_conflict) {
  char name[256];
  struct rec recs[12];
  uint16_t counts[4];
  bool v6;
  size_t len, n;
  uint8_t srv[64] = {0, 0, 0, 0, 0, 81};
  struct w w;

  pbl_test_assert_eq(pbl_net_mdns_add_service(&s_http), 0);
  prv_announced();

  prv_hdr(&w, 0U, 0x8400U, 0U, 1U, 0U, 0U);
  prv_rr(&w, "My Device._http._tcp.local", T_SRV, 1U | TOP, 120U, srv,
         6U + prv_name(&srv[6], nullptr, "other.local"));
  prv_rx4(&w, PORT, &s_group4);
  prv_tick(0U);
  prv_rx4(&w, PORT, &s_group4);

  // Renamed once its probe is answered, the host keeping its name
  s_num_tx = 0;
  prv_tick(0U);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 12U, counts);
  prv_read_name(&prv_sent(0, &v6, nullptr, &len)[HDR_LEN], name);
  pbl_test_assert_str_eq(name, "pebble.local");
  pbl_test_assert(prv_find(recs, n, "My Device (2)._http._tcp.local", T_SRV) != nullptr);
}

PBL_TEST(net_mdns, simultaneous_probes) {
  const struct pbl_net_ipv4_addr higher = {{192, 168, 1, 200}};
  const struct pbl_net_ipv4_addr lower = {{192, 168, 1, 5}};
  struct w w;

  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), 0);
  prv_tick(250U);
  s_num_tx = 0;

  // Theirs lower: ours goes on
  prv_hdr(&w, 0U, 0U, 1U, 0U, 1U, 0U);
  prv_q(&w, "pebble.local", T_ANY, 1U | TOP);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, lower.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  prv_tick(250U);
  pbl_test_assert_eq(prv_n(), 2);

  // Theirs higher: ours waits a second, then starts over
  prv_hdr(&w, 0U, 0U, 1U, 0U, 1U, 0U);
  prv_q(&w, "pebble.local", T_ANY, 1U | TOP);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, higher.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  prv_tick(250U);
  prv_tick(250U);
  prv_tick(250U);
  pbl_test_assert_eq(prv_n(), 2);
  prv_tick(250U);
  pbl_test_assert_eq(prv_n(), 4);
}

PBL_TEST(net_mdns, simultaneous_probes_of_both_families) {
  const struct pbl_net_ipv6_addr higher = {{0xFE, 0x80, [8] = 0xFF, [15] = 1}};
  const struct pbl_net_ipv6_addr lower = {{0xFE, 0x80, [15] = 1}};
  const struct pbl_net_ipv4_addr higher4 = {{192, 168, 1, 200}};
  struct w w;

  prv_ready();
  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), 0);
  prv_tick(250U);
  s_num_tx = 0;

  // The same set, in another order: no one defers
  prv_hdr(&w, 0U, 0U, 1U, 0U, 2U, 0U);
  prv_q(&w, "pebble.local", T_ANY, 1U | TOP);
  prv_rr(&w, "pebble.local", T_AAAA, 1U, 120U, s_ll.b, 16U);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, s_our_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  prv_tick(250U);
  pbl_test_assert_eq(prv_n(), 2);

  // The first records equal, their second higher: ours waits a second, then starts over
  pbl_test_assert(memcmp(higher.b, s_ll.b, 16) > 0);
  prv_hdr(&w, 0U, 0U, 1U, 0U, 2U, 0U);
  prv_q(&w, "pebble.local", T_ANY, 1U | TOP);
  prv_rr(&w, "pebble.local", T_AAAA, 1U, 120U, higher.b, 16U);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, s_our_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  prv_tick(750U);
  pbl_test_assert_eq(prv_n(), 2);
  prv_tick(250U);
  pbl_test_assert_eq(prv_n(), 4);

  // Their second lower: ours goes on
  prv_hdr(&w, 0U, 0U, 1U, 0U, 2U, 0U);
  prv_q(&w, "pebble.local", T_ANY, 1U | TOP);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, s_our_ip.b, 4U);
  prv_rr(&w, "pebble.local", T_AAAA, 1U, 120U, lower.b, 16U);
  prv_rx4(&w, PORT, &s_group4);
  prv_tick(250U);
  pbl_test_assert_eq(prv_n(), 6);

  // Their first higher, whatever follows: ours waits
  prv_hdr(&w, 0U, 0U, 1U, 0U, 2U, 0U);
  prv_q(&w, "pebble.local", T_ANY, 1U | TOP);
  prv_rr(&w, "pebble.local", T_AAAA, 1U, 120U, lower.b, 16U);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, higher4.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  prv_tick(750U);
  pbl_test_assert_eq(prv_n(), 6);
}

PBL_TEST(net_mdns, defends_against_probes) {
  struct w w;

  prv_announced();
  prv_learn_peer4();
  prv_query4("pebble.local", T_A);
  pbl_test_assert_eq(prv_n(), 1);

  // A probe for our name is answered even within the second, as it asks, to the prober
  prv_hdr(&w, 0U, 0U, 1U, 0U, 1U, 0U);
  prv_q(&w, "pebble.local", T_ANY, 1U | TOP);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, s_peer_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 2);

  // Later probes may not ask for unicast: multicast, still within the second
  prv_hdr(&w, 0U, 0U, 1U, 0U, 1U, 0U);
  prv_q(&w, "pebble.local", T_ANY, 1U);
  prv_rr(&w, "pebble.local", T_A, 1U, 120U, s_peer_ip.b, 4U);
  prv_rx4(&w, PORT, &s_group4);
  pbl_test_assert_eq(prv_n(), 3);
  pbl_test_assert(memcmp(&s_tx[2][ETH_LEN + 16], s_group4.b, 4) == 0);
}

PBL_TEST(net_mdns, new_address_announced) {
  struct rec recs[8];
  uint16_t counts[4];
  bool v6;
  size_t len, n;

  prv_announced();
  s_nif.ipv4_addr = (struct pbl_net_ipv4_addr){{192, 168, 1, 11}};
  prv_tick(0U);
  pbl_test_assert_eq(prv_n(), 2);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 8U, counts);
  pbl_test_assert(memcmp(prv_find(recs, n, "pebble.local", T_A)->rd, s_nif.ipv4_addr.b, 4) == 0);
  prv_tick(1000U);
  pbl_test_assert_eq(prv_n(), 4);
}

PBL_TEST(net_mdns, stop) {
  struct rec recs[8];
  uint16_t counts[4];
  bool v6;
  size_t len, n;

  prv_announced();
  pbl_test_assert_eq(pbl_net_mdns_stop(), 0);
  pbl_test_assert_eq(prv_n(), 2);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 8U, counts);
  pbl_test_assert_eq(prv_find(recs, n, "pebble.local", T_A)->ttl, 0);
  pbl_test_assert(!pbl_net__mcast_joined4(&s_nif, &s_group4));
  pbl_test_assert(!pbl_net__mcast_joined6(&s_nif, &s_group6));
  pbl_test_assert_eq(pbl_net__mdns_tick(), UINT32_MAX);
  pbl_test_assert_eq(pbl_net_mdns_stop(), -EALREADY);

  // Its port is for sockets again
  s_num_tx = 0;
  prv_query4("pebble.local", T_A);
  pbl_test_assert_eq(prv_n(), 0);
  net_test_assert_no_leak();
}

// Sent before, the records are withdrawn though the names are probed again, for another service
PBL_TEST(net_mdns, withdrawn_while_probing_again) {
  static const struct pbl_net_mdns_service ipp = {
    .instance = "Other",
    .type = "_ipp._tcp",
    .port = 631U
  };
  struct rec recs[12];
  uint16_t counts[4];
  bool v6;
  size_t len, n;

  pbl_test_assert_eq(pbl_net_mdns_add_service(&s_http), 0);
  prv_announced();
  pbl_test_assert_eq(pbl_net_mdns_add_service(&ipp), 0);

  pbl_test_assert_eq(pbl_net_mdns_remove_service(&s_http), 0);
  pbl_test_assert_eq(prv_n(), 2);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 12U, counts);
  pbl_test_assert_eq(prv_find(recs, n, "My Device._http._tcp.local", T_SRV)->ttl, 0);

  // Never announced
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_mdns_remove_service(&ipp), 0);
  pbl_test_assert_eq(prv_n(), 0);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&ipp), 0);

  pbl_test_assert_eq(pbl_net_mdns_stop(), 0);
  pbl_test_assert_eq(prv_n(), 2);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 12U, counts);
  pbl_test_assert_eq(prv_find(recs, n, "pebble.local", T_A)->ttl, 0);
  pbl_test_assert(prv_find(recs, n, "Other._ipp._tcp.local", T_SRV) == nullptr);

  // Nor by a responder started again
  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), 0);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_mdns_stop(), 0);
  pbl_test_assert_eq(prv_n(), 0);
}

PBL_TEST(net_mdns, type_of_two_services_not_withdrawn) {
  static const char *const list = "_services._dns-sd._udp.local";
  static const struct pbl_net_mdns_service other = {
    .instance = "Other",
    .type = "_HTTP._tcp",
    .port = 81U
  };
  struct rec recs[12];
  uint16_t counts[4];
  bool v6;
  size_t len, n;

  pbl_test_assert_eq(pbl_net_mdns_add_service(&s_http), 0);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&other), 0);
  prv_announced();

  pbl_test_assert_eq(pbl_net_mdns_remove_service(&other), 0);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 12U, counts);
  pbl_test_assert_eq(prv_find(recs, n, "Other._HTTP._tcp.local", T_SRV)->ttl, 0);
  pbl_test_assert(prv_find(recs, n, list, T_PTR) == nullptr);

  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_mdns_remove_service(&s_http), 0);
  n = prv_parse(prv_sent(0, &v6, nullptr, &len), recs, 12U, counts);
  pbl_test_assert_eq(prv_find(recs, n, list, T_PTR)->ttl, 0);
}

// Messages are of the size a router advertised, or IPv6 would not send them
PBL_TEST(net_mdns, messages_fit_the_ipv6_mtu) {
  static char big[2][199];
  static char inst[21];
  static const char *const txt[] = {big[0], big[1]};
  static const struct pbl_net_mdns_service a =
      {.instance = inst, .type = "_a._tcp", .txt = txt, .n_txt = 2U};
  static const struct pbl_net_mdns_service b =
      {.instance = inst, .type = "_b._tcp", .txt = txt, .n_txt = 2U};
  static const struct pbl_net_mdns_service *const svcs[] = {&a, &b};
  bool v6;
  size_t len;

  // Records of more than 1280 bytes and less than 1500
  memset(inst, 'i', 20);
  memset(big[0], 'x', 198);
  memset(big[1], 'y', 198);
  s_nif.ipv6_mtu = 1280U;
  for (size_t i = 0; i < 2; i++) {
    pbl_test_assert_eq(pbl_net_mdns_add_service(svcs[i]), 0);
  }

  prv_announced();
  pbl_test_assert_eq(pbl_net_mdns_stop(), 0);
  pbl_test_assert_eq(prv_n(), 2);
  (void)prv_sent(1, &v6, nullptr, &len);
  pbl_test_assert(v6);
  pbl_test_assert(len + UDP_LEN + IP6_LEN <= 1280U);

  // Without IPv6, of the size of the link
  memset(s_nif.ipv6_addrs, 0, sizeof(s_nif.ipv6_addrs));
  s_nif.ipv6_mtu = 0U;
  s_nif.mtu = 1000U;
  prv_announced();
  pbl_test_assert_eq(pbl_net_mdns_stop(), 0);
  pbl_test_assert_eq(prv_n(), 1);
  (void)prv_sent(0, &v6, nullptr, &len);
  pbl_test_assert(!v6);
  pbl_test_assert(len + UDP_LEN + IP4_LEN <= 1000U);
  s_nif.mtu = PBL_NET__MTU;
}

PBL_TEST(net_mdns, longest_type_leaves_room_for_a_rename) {
  static char type[245];
  static struct pbl_net_mdns_service svc = {.instance = "x", .type = type};

  // Of 244 characters: "x" and the type fit a name, "x (2)" and the type do not
  for (size_t i = 0; i < 239; i++) {
    type[i] = i % 60 == 0 ? '_' : i % 60 == 59 ? '.' : 'a';
  }
  strcpy(&type[239], "._tcp");
  pbl_test_assert_eq(pbl_net_mdns_add_service(&svc), -EINVAL);

  strcpy(&type[231], "._tcp");
  pbl_test_assert_eq(pbl_net_mdns_add_service(&svc), 0);
}

PBL_TEST(net_mdns, errors) {
  static const struct pbl_net_mdns_service bad_type = {.instance = "x", .type = "http._tcp"};
  static const struct pbl_net_mdns_service bad_proto = {.instance = "x", .type = "_http._sctp"};
  static const struct pbl_net_mdns_service no_inst = {.instance = "", .type = "_http._tcp"};
  static const char *const empty[] = {""};
  static const struct pbl_net_mdns_service bad_txt =
      {.instance = "x", .type = "_http._tcp", .txt = empty, .n_txt = 1U};
  static const struct pbl_net_mdns_service a = {.instance = "a", .type = "_a._udp"};
  static const struct pbl_net_mdns_service b = {.instance = "b", .type = "_b._udp"};
  char host[64];

  pbl_test_assert_eq(pbl_net_mdns_start(1, ""), -EINVAL);
  pbl_test_assert_eq(pbl_net_mdns_start(1, "a.b"), -EINVAL);
  pbl_test_assert_eq(pbl_net_mdns_start(1, "-a"), -EINVAL);
  pbl_test_assert_eq(pbl_net_mdns_start(1, nullptr), -EINVAL);
  pbl_test_assert_eq(pbl_net_mdns_start(0, "pebble"), -ENODEV);
  pbl_test_assert_eq(pbl_net_mdns_start(2, "pebble"), -ENODEV);
  pbl_test_assert_eq(pbl_net_mdns_get_host(host, sizeof(host)), -EALREADY);
  pbl_test_assert_eq(pbl_net_mdns_stop(), -EALREADY);

  pbl_test_assert_eq(pbl_net_mdns_start(1, "Pebble-1"), 0);
  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), -EALREADY);

  pbl_test_assert_eq(pbl_net_mdns_add_service(&bad_type), -EINVAL);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&bad_proto), -EINVAL);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&no_inst), -EINVAL);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&bad_txt), -EINVAL);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&a), 0);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&a), -EALREADY);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&b), 0);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&s_http), -ENOBUFS);
  pbl_test_assert_eq(pbl_net_mdns_remove_service(&s_http), -ENOENT);
  pbl_test_assert_eq(pbl_net_mdns_remove_service(&a), 0);
  pbl_test_assert_eq(pbl_net_mdns_add_service(&s_http), 0);
  pbl_test_assert_eq(pbl_net_mdns_stop(), 0);

  // Without two groups free
  s_nif.groups[0].refs = 1U;
  s_nif.groups[0].family = PBL_NET_IPV4;
  s_nif.groups[1].refs = 1U;
  s_nif.groups[1].family = PBL_NET_IPV4;
  s_nif.groups[1].ipv4 = (struct pbl_net_ipv4_addr){{239, 0, 0, 1}};
  pbl_test_assert_eq(pbl_net_mdns_start(1, "pebble"), -ENOBUFS);
  pbl_test_assert_eq(s_nif.groups[2].refs, 0);
}
