/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DECLARE(net, CONFIG_NET_LOG_LEVEL);

// Neighbor discovery (RFC 4861) and stateless address autoconfiguration (RFC 4862), as a host.
// Messages are taken only from the link (hop limit 255) and lists are bounded: what does not fit
// is ignored, never makes room. Redirects are not taken.

#define ND_RS 133U
#define ND_RA 134U
#define ND_NS 135U
#define ND_NA 136U

#define OPT_SLLAO  1U
#define OPT_TLLAO  2U
#define OPT_PREFIX 3U
#define OPT_MTU    5U
#define OPT_RDNSS  25U

#define NA_FLAG_ROUTER    0x80000000U
#define NA_FLAG_SOLICITED 0x40000000U
#define NA_FLAG_OVERRIDE  0x20000000U

#define PIO_FLAG_ON_LINK 0x80U
#define PIO_FLAG_AUTO    0x40U
#define PIO_LEN          30U

#define ND_HOP_LIMIT 255U
#define NS_NA_LEN    24U
#define RA_LEN       16U
#define LLADDR_LEN   8U
#define SLAAC_PLEN   64U

#define REACHABLE_MS   30000U
#define RETRANS_MS     1000U
#define DELAY_MS       5000U
#define MAX_SOLICIT    3U
#define RS_INTERVAL_MS 4000U
#define MAX_RS         3U
// Attempts at another interface ID after a duplicate, RFC 7217 IDGEN_RETRIES
#define DAD_RETRIES 3U
#define TWO_HOURS_S 7200U

enum prv_nbr_state {
  NBR_FREE,
  NBR_INCOMPLETE,
  NBR_REACHABLE,
  NBR_STALE,
  NBR_DELAY,
  NBR_PROBE,
};

static const struct pbl_net_ipv6_addr s_all_nodes = {
  {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01}
};
static const struct pbl_net_ipv6_addr s_all_routers = {
  {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02}
};

static void prv_nbr_free(struct pbl_net__nbr *e) {
  pbl_net__buf_free(e->pending);
  *e = (struct pbl_net__nbr){0};
}

void pbl_net__nd_reset(struct pbl_net__if *nif) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->nbrs); i++) {
    prv_nbr_free(&nif->nbrs[i]);
  }

  memset(nif->routers, 0, sizeof(nif->routers));
  memset(nif->prefixes, 0, sizeof(nif->prefixes));
  nif->rs_count = 0U;
  nif->rs_ms = 0U;
  nif->ra_seen = false;
  pbl_net__dns_set_servers(nif, PBL_NET__DNS_RDNSS, nullptr, 0U, 0U);
}

static struct pbl_net__nbr *prv_nbr_find(struct pbl_net__if *nif,
                                         const struct pbl_net_ipv6_addr *ip) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->nbrs); i++) {
    if (nif->nbrs[i].state != NBR_FREE && pbl_net__ipv6_eq(&nif->nbrs[i].ip, ip)) {
      return &nif->nbrs[i];
    }
  }

  return nullptr;
}

// A free entry, else the oldest resolved one: resolutions in progress are never evicted
static struct pbl_net__nbr *prv_nbr_alloc(struct pbl_net__if *nif,
                                          const struct pbl_net_ipv6_addr *ip) {
  struct pbl_net__nbr *oldest = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->nbrs); i++) {
    struct pbl_net__nbr *e = &nif->nbrs[i];

    if (e->state == NBR_FREE) {
      oldest = e;
      break;
    }
    if (e->state != NBR_INCOMPLETE && (oldest == nullptr || e->time_ms < oldest->time_ms)) {
      oldest = e;
    }
  }

  if (oldest != nullptr) {
    prv_nbr_free(oldest);
    oldest->ip = *ip;
  }

  return oldest;
}

static bool prv_valid_mac(const uint8_t *mac) {
  static const uint8_t zero[PBL_NET__MAC_LEN] = {0};

  return (mac[0] & 0x01U) == 0U && memcmp(mac, zero, PBL_NET__MAC_LEN) != 0;
}

static void prv_nbr_set(struct pbl_net__if *nif, struct pbl_net__nbr *e, const uint8_t *mac,
                        enum prv_nbr_state state) {
  struct pbl_net__buf *pending = e->pending;

  memcpy(e->mac, mac, PBL_NET__MAC_LEN);
  e->state = state;
  e->time_ms = pbl_net__now_ms();
  e->pending = nullptr;

  if (pending != nullptr) {
    (void)pbl_net__eth_output(nif, pending, e->mac, PBL_NET__ETHERTYPE_IPV6);
  }
}

// Learns the address a neighbor gave in a solicitation for us or an advertisement of a router
static void prv_nbr_learn(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *ip,
                          const uint8_t *mac) {
  struct pbl_net__nbr *e;

  // No one to resolve on a link to one peer
  if (nif->p2p) {
    return;
  }

  e = prv_nbr_find(nif, ip);
  if (e == nullptr) {
    e = prv_nbr_alloc(nif, ip);
    if (e != nullptr) {
      prv_nbr_set(nif, e, mac, NBR_STALE);
    }
  } else if (e->state == NBR_INCOMPLETE || memcmp(e->mac, mac, PBL_NET__MAC_LEN) != 0) {
    prv_nbr_set(nif, e, mac, NBR_STALE);
  }
}

static void prv_send(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *src,
                     const struct pbl_net_ipv6_addr *dst, const struct pbl_net_ipv6_addr *next_hop,
                     const uint8_t *msg, size_t len) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  uint8_t *p;

  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, len);
  memcpy(p, msg, len);
  pbl_put_be16(0U, &p[2]);
  if (!pbl_net__tx_csum(nif, b)) {
    pbl_put_be16(pbl_net__ipv6_cksum(src, dst, PBL_NET__IP_PROTO_ICMPV6, p, len), &p[2]);
  }

  (void)pbl_net__ipv6_output(nif, b, PBL_NET__IP_PROTO_ICMPV6, src, dst, ND_HOP_LIMIT, next_hop);
}

// Our link layer address as option @p type, if the link has them: returns its length
static size_t prv_put_lladdr(uint8_t *p, uint8_t type, const struct pbl_net__if *nif) {
  if (nif->p2p) {
    return 0U;
  }

  p[0] = type;
  p[1] = 1U;
  memcpy(&p[2], nif->mac, PBL_NET__MAC_LEN);

  return LLADDR_LEN;
}

// A duplicate address check when @p dad, else a resolution: to the solicited-node group, or to
// the neighbor itself when probing it
static void prv_send_ns(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *target, bool dad,
                        bool unicast) {
  struct pbl_net_ipv6_addr src = {0};
  struct pbl_net_ipv6_addr dst;
  uint8_t msg[NS_NA_LEN + LLADDR_LEN] = {ND_NS};
  size_t len = NS_NA_LEN;

  if (!dad) {
    if (pbl_net__ipv6_select_src(nif, target, &src) != 0) {
      return;
    }
    len += prv_put_lladdr(&msg[NS_NA_LEN], OPT_SLLAO, nif);
  }

  if (unicast) {
    dst = *target;
  } else {
    pbl_net__ipv6_solicited_node(target, &dst);
  }

  memcpy(&msg[8], target->b, PBL_NET__IPV6_ADDR_LEN);

  prv_send(nif, &src, &dst, unicast ? target : nullptr, msg, len);
}

static void prv_send_na(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *target,
                        const struct pbl_net_ipv6_addr *dst, uint32_t flags) {
  uint8_t msg[NS_NA_LEN + LLADDR_LEN] = {ND_NA};
  size_t len = NS_NA_LEN;

  pbl_put_be32(flags, &msg[4]);
  memcpy(&msg[8], target->b, PBL_NET__IPV6_ADDR_LEN);
  len += prv_put_lladdr(&msg[NS_NA_LEN], OPT_TLLAO, nif);

  prv_send(nif, target, dst, pbl_net__ipv6_is_mcast(dst) ? nullptr : dst, msg, len);
}

static void prv_send_rs(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *src) {
  uint8_t msg[8U + LLADDR_LEN] = {ND_RS};
  size_t len = 8U + prv_put_lladdr(&msg[8], OPT_SLLAO, nif);

  prv_send(nif, src, &s_all_routers, nullptr, msg, len);
}

// Walks the options. Returns false at their end, or failing @p rd on a malformed one
static bool prv_next_opt(struct pbl_net__rd *rd, uint8_t *type, struct pbl_net__rd *body) {
  uint8_t units;
  const uint8_t *p;

  if (pbl_net__rd_left(rd) == 0U) {
    return false;
  }

  *type = pbl_net__rd_u8(rd);
  units = pbl_net__rd_u8(rd);
  if (units == 0U) {
    rd->err = true;
    return false;
  }

  p = pbl_net__rd_bytes(rd, (size_t)units * 8U - 2U);
  if (p == nullptr) {
    return false;
  }

  *body = pbl_net__rd(p, (size_t)units * 8U - 2U);

  return true;
}

static bool prv_read_addr(struct pbl_net__rd *rd, struct pbl_net_ipv6_addr *addr) {
  const uint8_t *p = pbl_net__rd_bytes(rd, PBL_NET__IPV6_ADDR_LEN);

  if (p == nullptr) {
    return false;
  }

  memcpy(addr->b, p, PBL_NET__IPV6_ADDR_LEN);

  return true;
}

// Options are all well formed, and the link-layer address of @p want if there is one
static bool prv_parse_opts(struct pbl_net__rd rd, uint8_t want, const uint8_t **lladdr) {
  struct pbl_net__rd body;
  uint8_t type;

  *lladdr = nullptr;

  while (prv_next_opt(&rd, &type, &body)) {
    if (type == want && pbl_net__rd_left(&body) == PBL_NET__MAC_LEN) {
      *lladdr = pbl_net__rd_bytes(&body, PBL_NET__MAC_LEN);
    }
  }

  return pbl_net__rd_ok(&rd) && (*lladdr == nullptr || prv_valid_mac(*lladdr));
}

static void prv_dad_failed(struct pbl_net__if *nif, struct pbl_net__ipv6_ifaddr *ifa) {
  struct pbl_net__ipv6_ifaddr old = *ifa;
  struct pbl_net_ipv6_addr addr;
  uint8_t counter = old.dad_counter;

  nif->stats.dad_failures++;
  PBL_LOG_WRN("IPv6 duplicate address");

  pbl_net__ipv6_del_addr(nif, ifa);

  do {
    if (++counter > DAD_RETRIES) {
      return;
    }
  } while (!pbl_net__ipv6_make_addr(nif, old.addr.b, counter, &addr));

  ifa = pbl_net__ipv6_add_addr(nif, &addr, counter, 0U, 0U);
  if (ifa != nullptr) {
    ifa->preferred_until_ms = old.preferred_until_ms;
    ifa->valid_until_ms = old.valid_until_ms;
  }
}

static void prv_ns_input(struct pbl_net__if *nif, struct pbl_net__rd *rd,
                         const struct pbl_net__ipv6_info *ip) {
  bool unspec = pbl_net__ipv6_is_unspecified(&ip->src);
  struct pbl_net_ipv6_addr target, group;
  struct pbl_net__ipv6_ifaddr *ifa;
  const uint8_t *sllao;

  (void)pbl_net__rd_skip(rd, 4U);
  if (!prv_read_addr(rd, &target) || !prv_parse_opts(*rd, OPT_SLLAO, &sllao) ||
      pbl_net__ipv6_is_mcast(&target)) {
    return;
  }

  // Duplicate checks go to the solicited-node group of the address, without a link address
  pbl_net__ipv6_solicited_node(&target, &group);
  if (unspec && (!pbl_net__ipv6_eq(&ip->dst, &group) || sllao != nullptr)) {
    return;
  }

  ifa = pbl_net__ipv6_find_addr(nif, &target);
  if (ifa == nullptr) {
    return;
  }

  if (ifa->state == PBL_NET__IPV6_ADDR_TENTATIVE) {
    if (unspec) {
      prv_dad_failed(nif, ifa);
    }
    return;
  }

  if (unspec) {
    prv_send_na(nif, &target, &s_all_nodes, NA_FLAG_OVERRIDE);
    return;
  }

  if (sllao != nullptr) {
    prv_nbr_learn(nif, &ip->src, sllao);
  }

  prv_send_na(nif, &target, &ip->src, NA_FLAG_SOLICITED | NA_FLAG_OVERRIDE);
}

static void prv_router_del(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *ip) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->routers); i++) {
    if (nif->routers[i].used && pbl_net__ipv6_eq(&nif->routers[i].ip, ip)) {
      nif->routers[i].used = false;
    }
  }
}

// Advertisements only answer our solicitations: those nobody asked for, and those for neighbors
// we are not resolving or probing, cannot redirect our traffic
static void prv_na_input(struct pbl_net__if *nif, struct pbl_net__rd *rd,
                         const struct pbl_net__ipv6_info *ip) {
  uint32_t flags = pbl_net__rd_be32(rd);
  struct pbl_net_ipv6_addr target;
  struct pbl_net__ipv6_ifaddr *ifa;
  struct pbl_net__nbr *e;
  const uint8_t *tllao;
  bool solicited = (flags & NA_FLAG_SOLICITED) != 0U;

  if (!prv_read_addr(rd, &target) || !prv_parse_opts(*rd, OPT_TLLAO, &tllao) ||
      pbl_net__ipv6_is_mcast(&target) || (ip->mcast && solicited)) {
    return;
  }

  ifa = pbl_net__ipv6_find_addr(nif, &target);
  if (ifa != nullptr) {
    if (ifa->state == PBL_NET__IPV6_ADDR_TENTATIVE) {
      prv_dad_failed(nif, ifa);
    } else {
      PBL_LOG_WRN("IPv6 address conflict");
    }
    return;
  }

  e = prv_nbr_find(nif, &target);
  if (e == nullptr) {
    return;
  }

  if (e->state == NBR_INCOMPLETE) {
    if (tllao != nullptr) {
      prv_nbr_set(nif, e, tllao, solicited ? NBR_REACHABLE : NBR_STALE);
    }
  } else if (e->state == NBR_PROBE && solicited) {
    if (tllao == nullptr || memcmp(e->mac, tllao, PBL_NET__MAC_LEN) == 0) {
      prv_nbr_set(nif, e, e->mac, NBR_REACHABLE);
    } else if ((flags & NA_FLAG_OVERRIDE) != 0U) {
      prv_nbr_set(nif, e, tllao, NBR_REACHABLE);
    }
  } else {
    return;
  }

  if ((flags & NA_FLAG_ROUTER) == 0U) {
    prv_router_del(nif, &target);
  }
}

static uint64_t prv_deadline(uint64_t now, uint32_t s) {
  return s == UINT32_MAX ? UINT64_MAX : now + (uint64_t)s * 1000U;
}

static bool prv_prefix_match(const struct pbl_net_ipv6_addr *a, const struct pbl_net_ipv6_addr *p,
                             uint8_t len) {
  size_t bytes = len / 8U;
  uint8_t bits = len % 8U;

  if (memcmp(a->b, p->b, bytes) != 0) {
    return false;
  }

  return bits == 0U || ((a->b[bytes] ^ p->b[bytes]) & (uint8_t)(0xFFU << (8U - bits))) == 0U;
}

static void prv_onlink_update(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *prefix,
                              uint8_t len, uint32_t valid_s) {
  struct pbl_net__prefix *slot = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->prefixes); i++) {
    struct pbl_net__prefix *p = &nif->prefixes[i];

    if (p->used && p->len == len && pbl_net__ipv6_eq(&p->prefix, prefix)) {
      slot = p;
      break;
    }
    if (!p->used && slot == nullptr) {
      slot = p;
    }
  }

  if (slot == nullptr) {
    return;
  }

  if (valid_s == 0U) {
    if (slot->used && slot->len == len && pbl_net__ipv6_eq(&slot->prefix, prefix)) {
      slot->used = false;
    }
    return;
  }

  *slot = (struct pbl_net__prefix){
    .used = true,
    .len = len,
    .prefix = *prefix,
    .until_ms = prv_deadline(pbl_net__now_ms(), valid_s),
  };
}

// RFC 4862 5.5.3: lifetimes of an address already made from the prefix are refreshed, its valid
// lifetime shortened below two hours only by a longer one, against advertisements cutting it
static void prv_slaac(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *prefix,
                      uint32_t preferred_s, uint32_t valid_s) {
  uint64_t now = pbl_net__now_ms();
  struct pbl_net_ipv6_addr addr;
  uint8_t counter = 0U;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];
    uint64_t until = prv_deadline(now, valid_s);

    if (ifa->state == PBL_NET__IPV6_ADDR_FREE || pbl_net__ipv6_is_link_local(&ifa->addr) ||
        memcmp(ifa->addr.b, prefix->b, 8U) != 0) {
      continue;
    }

    ifa->preferred_until_ms = prv_deadline(now, preferred_s);
    if (ifa->state == PBL_NET__IPV6_ADDR_DEPRECATED && preferred_s > 0U) {
      ifa->state = PBL_NET__IPV6_ADDR_PREFERRED;
      pbl_net__event(nif, PBL_NET_EVENT_IPV6);
    }

    if (valid_s > TWO_HOURS_S || until > ifa->valid_until_ms) {
      ifa->valid_until_ms = until;
    } else if (ifa->valid_until_ms - now > (uint64_t)TWO_HOURS_S * 1000U) {
      ifa->valid_until_ms = now + (uint64_t)TWO_HOURS_S * 1000U;
    }
    return;
  }

  if (valid_s == 0U) {
    return;
  }

  while (!pbl_net__ipv6_make_addr(nif, prefix->b, counter, &addr)) {
    if (++counter > DAD_RETRIES) {
      return;
    }
  }

  (void)pbl_net__ipv6_add_addr(nif, &addr, counter, preferred_s, valid_s);
}

static void prv_prefix_opt(struct pbl_net__if *nif, struct pbl_net__rd *body) {
  uint8_t len = pbl_net__rd_u8(body);
  uint8_t flags = pbl_net__rd_u8(body);
  uint32_t valid_s = pbl_net__rd_be32(body);
  uint32_t preferred_s = pbl_net__rd_be32(body);
  struct pbl_net_ipv6_addr prefix = {0};

  (void)pbl_net__rd_skip(body, 4U);
  const uint8_t *p = pbl_net__rd_bytes(body, PBL_NET__IPV6_ADDR_LEN);

  if (!pbl_net__rd_ok(body) || len > 128U) {
    return;
  }

  // Bits past the prefix length are not taken
  for (uint8_t i = 0U; i < len; i++) {
    prefix.b[i / 8U] |= p[i / 8U] & (uint8_t)(0x80U >> (i % 8U));
  }

  if (pbl_net__ipv6_is_link_local(&prefix) || pbl_net__ipv6_is_mcast(&prefix)) {
    return;
  }

  if ((flags & PIO_FLAG_ON_LINK) != 0U) {
    prv_onlink_update(nif, &prefix, len, valid_s);
  }

  if ((flags & PIO_FLAG_AUTO) != 0U && len == SLAAC_PLEN && preferred_s <= valid_s) {
    prv_slaac(nif, &prefix, preferred_s, valid_s);
  }
}

static void prv_router_update(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *ip,
                              uint16_t lifetime_s) {
  struct pbl_net__router *slot = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->routers); i++) {
    struct pbl_net__router *r = &nif->routers[i];

    if (r->used && pbl_net__ipv6_eq(&r->ip, ip)) {
      slot = r;
      break;
    }
    if (!r->used && slot == nullptr) {
      slot = r;
    }
  }

  if (lifetime_s == 0U) {
    prv_router_del(nif, ip);
  } else if (slot != nullptr) {
    *slot = (struct pbl_net__router){
      .used = true,
      .ip = *ip,
      .until_ms = pbl_net__now_ms() + (uint64_t)lifetime_s * 1000U,
    };
  }
}

// DNS servers of a router (RFC 8106): those that could be ours, for the lifetime given, 0 taking
// them away
static void prv_rdnss_opt(struct pbl_net__if *nif, struct pbl_net__rd *body) {
  uint32_t lifetime_s;

  (void)pbl_net__rd_skip(body, 2U);
  lifetime_s = pbl_net__rd_be32(body);

  while (pbl_net__rd_left(body) >= PBL_NET__IPV6_ADDR_LEN) {
    struct pbl_net_ipv6_addr a;

    memcpy(a.b, pbl_net__rd_bytes(body, PBL_NET__IPV6_ADDR_LEN), sizeof(a.b));
    if (!pbl_net__ipv6_is_unspecified(&a) && !pbl_net__ipv6_is_mcast(&a) &&
        !(a.b[0] == 0U && a.b[15] == 1U && a.b[14] == 0U)) {
      pbl_net__dns_update_rdnss(nif, &a, lifetime_s);
    }
  }
}

static void prv_ra_input(struct pbl_net__if *nif, struct pbl_net__rd *rd,
                         const struct pbl_net__ipv6_info *ip) {
  uint8_t cur_hop_limit = pbl_net__rd_u8(rd);
  struct pbl_net__rd opts, body;
  const uint8_t *sllao;
  uint16_t lifetime_s;
  uint8_t type;

  (void)pbl_net__rd_u8(rd);
  lifetime_s = pbl_net__rd_be16(rd);
  (void)pbl_net__rd_skip(rd, 8U);

  if (!pbl_net__ipv6_is_link_local(&ip->src) || !prv_parse_opts(*rd, OPT_SLLAO, &sllao)) {
    return;
  }

  nif->ra_seen = true;

  if (cur_hop_limit != 0U) {
    nif->ipv6_hop_limit = cur_hop_limit;
  }

  prv_router_update(nif, &ip->src, lifetime_s);

  if (sllao != nullptr) {
    prv_nbr_learn(nif, &ip->src, sllao);
  }

  opts = *rd;
  while (prv_next_opt(&opts, &type, &body)) {
    if (type == OPT_PREFIX && pbl_net__rd_left(&body) == PIO_LEN) {
      prv_prefix_opt(nif, &body);
    } else if (type == OPT_RDNSS && pbl_net__rd_left(&body) >= 6U + PBL_NET__IPV6_ADDR_LEN &&
               (pbl_net__rd_left(&body) - 6U) % PBL_NET__IPV6_ADDR_LEN == 0U) {
      prv_rdnss_opt(nif, &body);
    } else if (type == OPT_MTU && pbl_net__rd_left(&body) == 6U) {
      uint32_t mtu;

      (void)pbl_net__rd_skip(&body, 2U);
      mtu = pbl_net__rd_be32(&body);
      if (mtu >= PBL_NET__IPV6_MIN_MTU && mtu <= nif->mtu) {
        nif->ipv6_mtu = (uint16_t)mtu;
      }
    }
  }
}

void pbl_net__nd_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                       const struct pbl_net__ipv6_info *ip) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  uint8_t type = pbl_net__rd_u8(&rd);
  uint8_t code = pbl_net__rd_u8(&rd);
  size_t min_len = type == ND_RA ? RA_LEN : NS_NA_LEN;

  (void)pbl_net__rd_skip(&rd, 2U);

  if (ip->hop_limit != ND_HOP_LIMIT || code != 0U || b->len < min_len) {
    nif->stats.rx_dropped++;
    goto out;
  }

  switch (type) {
    case ND_NS:
      prv_ns_input(nif, &rd, ip);
      break;
    case ND_NA:
      prv_na_input(nif, &rd, ip);
      break;
    case ND_RA:
      prv_ra_input(nif, &rd, ip);
      break;
    default:
      break;
  }

out:
  pbl_net__buf_free(b);
}

// On-link: link-local destinations and those of advertised on-link prefixes (RFC 5942), else
// through a default router
int pbl_net__nd_next_hop(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst,
                         struct pbl_net_ipv6_addr *next_hop) {
  if (pbl_net__ipv6_is_link_local(dst)) {
    *next_hop = *dst;
    return 0;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->prefixes); i++) {
    if (nif->prefixes[i].used &&
        prv_prefix_match(dst, &nif->prefixes[i].prefix, nif->prefixes[i].len)) {
      *next_hop = *dst;
      return 0;
    }
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->routers); i++) {
    if (nif->routers[i].used) {
      *next_hop = nif->routers[i].ip;
      return 0;
    }
  }

  return -ENETUNREACH;
}

bool pbl_net__nd_on_link(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->prefixes); i++) {
    if (nif->prefixes[i].used &&
        prv_prefix_match(dst, &nif->prefixes[i].prefix, nif->prefixes[i].len)) {
      return true;
    }
  }

  return false;
}

bool pbl_net__nd_has_router(const struct pbl_net__if *nif) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->routers); i++) {
    if (nif->routers[i].used) {
      return true;
    }
  }

  return false;
}

int pbl_net__nd_output(struct pbl_net__if *nif, struct pbl_net__buf *b,
                       const struct pbl_net_ipv6_addr *next_hop) {
  struct pbl_net__nbr *e = prv_nbr_find(nif, next_hop);

  if (e != nullptr && e->state != NBR_INCOMPLETE) {
    if (e->state == NBR_STALE) {
      e->state = NBR_DELAY;
      e->time_ms = pbl_net__now_ms();
    }
    return pbl_net__eth_output(nif, b, e->mac, PBL_NET__ETHERTYPE_IPV6);
  }

  if (e == nullptr) {
    e = prv_nbr_alloc(nif, next_hop);
    if (e == nullptr) {
      nif->stats.tx_dropped++;
      pbl_net__buf_free(b);
      return -ENOBUFS;
    }
    e->state = NBR_INCOMPLETE;
    e->probes = 1U;
    e->time_ms = pbl_net__now_ms();
    prv_send_ns(nif, next_hop, false, false);
  }

  // One packet waits per neighbor, the newest, and only so many in all
  pbl_net__buf_free(e->pending);
  e->pending = nullptr;
  if (!pbl_net__buf_park(b)) {
    nif->stats.tx_dropped++;
    pbl_net__buf_free(b);
    return -ENOBUFS;
  }
  e->pending = b;

  return 0;
}

static void prv_addrs_tick(struct pbl_net__if *nif, uint64_t now) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];

    switch (ifa->state) {
      case PBL_NET__IPV6_ADDR_TENTATIVE:
        if (!ifa->dad_sent) {
          pbl_net__mld_join(nif, &ifa->addr);
          prv_send_ns(nif, &ifa->addr, true, false);
          ifa->dad_sent = true;
          ifa->dad_ms = now;
        } else if (now - ifa->dad_ms >= RETRANS_MS) {
          ifa->state = PBL_NET__IPV6_ADDR_PREFERRED;
          // Routers do not take the reports sent before there was an address to send them from
          // (RFC 3810 5.2.13)
          if (pbl_net__ipv6_is_link_local(&ifa->addr)) {
            nif->mld_report_due = true;
          }
          pbl_net__event(nif, PBL_NET_EVENT_IPV6);
          PBL_LOG_DBG("IPv6 address ready");
        }
        break;
      case PBL_NET__IPV6_ADDR_PREFERRED:
      case PBL_NET__IPV6_ADDR_DEPRECATED:
        if (now >= ifa->valid_until_ms) {
          pbl_net__ipv6_del_addr(nif, ifa);
        } else if (now >= ifa->preferred_until_ms) {
          ifa->state = PBL_NET__IPV6_ADDR_DEPRECATED;
        }
        break;
      default:
        break;
    }
  }
}

static void prv_nbrs_tick(struct pbl_net__if *nif, uint64_t now) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->nbrs); i++) {
    struct pbl_net__nbr *e = &nif->nbrs[i];
    uint64_t age = now - e->time_ms;

    switch (e->state) {
      case NBR_INCOMPLETE:
      case NBR_PROBE:
        if (age < RETRANS_MS) {
          break;
        }
        if (e->probes >= MAX_SOLICIT) {
          nif->stats.tx_dropped += e->pending != nullptr ? 1U : 0U;
          prv_nbr_free(e);
          break;
        }
        e->probes++;
        e->time_ms = now;
        prv_send_ns(nif, &e->ip, false, e->state == NBR_PROBE);
        break;
      case NBR_REACHABLE:
        if (age >= REACHABLE_MS) {
          e->state = NBR_STALE;
        }
        break;
      case NBR_DELAY:
        if (age >= DELAY_MS) {
          e->state = NBR_PROBE;
          e->probes = 1U;
          e->time_ms = now;
          prv_send_ns(nif, &e->ip, false, true);
        }
        break;
      default:
        break;
    }
  }
}

void pbl_net__nd_tick(struct pbl_net__if *nif) {
  uint64_t now = pbl_net__now_ms();
  const struct pbl_net_ipv6_addr *ll;

  prv_addrs_tick(nif, now);

  ll = pbl_net__ipv6_link_local(nif);
  if (ll != nullptr && !nif->ra_seen && nif->rs_count < MAX_RS &&
      (nif->rs_count == 0U || now - nif->rs_ms >= RS_INTERVAL_MS)) {
    nif->rs_count++;
    nif->rs_ms = now;
    prv_send_rs(nif, ll);
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->routers); i++) {
    if (nif->routers[i].used && now >= nif->routers[i].until_ms) {
      nif->routers[i].used = false;
    }
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->prefixes); i++) {
    if (nif->prefixes[i].used && now >= nif->prefixes[i].until_ms) {
      nif->prefixes[i].used = false;
    }
  }

  prv_nbrs_tick(nif, now);
}
