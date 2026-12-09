/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "cksum.h"
#include "net_private.h"
#include "random.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#include <pbl/util/size.h>

#define IPV6_VERSION   6U
#define HOP_LIMIT      64U
#define IID_OFF        8U
#define PREFIX_LEN     8U
#define MAX_EXT_HDRS   4U
#define OPT_PAD1       0U
#define OPT_PADN       1U
#define OPT_ROUTER_ALT 5U

#define PROTO_ROUTING 43U
#define PROTO_DSTOPTS 60U

#define GROUPS_MAX (CONFIG_NET_IPV6_ADDRS + 1U)

static const struct pbl_net_ipv6_addr s_all_nodes = {
  {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01}
};

static const uint8_t s_link_local_prefix[PREFIX_LEN] = {0xFE, 0x80};

bool pbl_net__ipv6_eq(const struct pbl_net_ipv6_addr *a, const struct pbl_net_ipv6_addr *b) {
  return memcmp(a->b, b->b, sizeof(a->b)) == 0;
}

bool pbl_net__ipv6_is_unspecified(const struct pbl_net_ipv6_addr *a) {
  static const struct pbl_net_ipv6_addr zero = {0};

  return pbl_net__ipv6_eq(a, &zero);
}

bool pbl_net__ipv6_is_mcast(const struct pbl_net_ipv6_addr *a) {
  return a->b[0] == 0xFFU;
}

bool pbl_net__ipv6_is_link_local(const struct pbl_net_ipv6_addr *a) {
  return a->b[0] == 0xFEU && (a->b[1] & 0xC0U) == 0x80U;
}

void pbl_net__ipv6_solicited_node(const struct pbl_net_ipv6_addr *a, struct pbl_net_ipv6_addr *g) {
  *g = (struct pbl_net_ipv6_addr){{0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01, 0xFF}};
  memcpy(&g->b[13], &a->b[13], 3U);
}

static bool prv_is_loopback(const struct pbl_net_ipv6_addr *a) {
  static const struct pbl_net_ipv6_addr loopback = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}
  };

  return pbl_net__ipv6_eq(a, &loopback);
}

static bool prv_is_v4_mapped(const struct pbl_net_ipv6_addr *a) {
  static const uint8_t prefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};

  return memcmp(a->b, prefix, sizeof(prefix)) == 0;
}

static bool prv_same_prefix(const struct pbl_net_ipv6_addr *a, const struct pbl_net_ipv6_addr *b) {
  return memcmp(a->b, b->b, PREFIX_LEN) == 0;
}

static bool prv_usable(const struct pbl_net__ipv6_ifaddr *ifa) {
  return ifa->state == PBL_NET__IPV6_ADDR_PREFERRED || ifa->state == PBL_NET__IPV6_ADDR_DEPRECATED;
}

// RFC 7217: a keyed hash of the prefix, the interface and the attempt. Reserved IDs (RFC 5453)
// are refused, so the caller tries the next attempt
bool pbl_net__ipv6_make_addr(const struct pbl_net__if *nif, const uint8_t prefix[8],
                             uint8_t dad_counter, struct pbl_net_ipv6_addr *addr) {
  static const uint8_t anycast[7] = {0xFD, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  static const uint8_t isatap[4] = {0x02, 0x00, 0x5E, 0xFE};
  uint8_t in[PREFIX_LEN + PBL_NET__MAC_LEN + 1U];
  uint64_t h;

  memcpy(in, prefix, PREFIX_LEN);
  memcpy(&in[PREFIX_LEN], nif->mac, PBL_NET__MAC_LEN);
  in[PREFIX_LEN + PBL_NET__MAC_LEN] = dad_counter;
  h = pbl_net__keyed_hash(in, sizeof(in));

  memcpy(addr->b, prefix, PREFIX_LEN);
  for (size_t i = 0U; i < 8U; i++) {
    addr->b[IID_OFF + i] = (uint8_t)(h >> (8U * i));
  }

  return h != 0U &&
         !(memcmp(&addr->b[IID_OFF], anycast, sizeof(anycast)) == 0 && addr->b[15] >= 0x80U) &&
         memcmp(&addr->b[IID_OFF], isatap, sizeof(isatap)) != 0;
}

static void prv_mcast_mac(const struct pbl_net_ipv6_addr *g, uint8_t mac[PBL_NET__MAC_LEN]) {
  mac[0] = 0x33U;
  mac[1] = 0x33U;
  memcpy(&mac[2], &g->b[12], 4U);
}

// All nodes, and the solicited-node group of each address, tentative ones too
static void prv_update_filter(struct pbl_net__if *nif) {
  uint8_t macs[GROUPS_MAX][PBL_NET__MAC_LEN];
  size_t n = 0U;

  prv_mcast_mac(&s_all_nodes, macs[n++]);

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    const struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];
    struct pbl_net_ipv6_addr g;

    if (ifa->state != PBL_NET__IPV6_ADDR_FREE) {
      pbl_net__ipv6_solicited_node(&ifa->addr, &g);
      prv_mcast_mac(&g, macs[n++]);
    }
  }

  nif->ops->set_filter(nif, macs, n);
}

static uint64_t prv_deadline(uint64_t now, uint32_t s) {
  return s == UINT32_MAX ? UINT64_MAX : now + (uint64_t)s * 1000U;
}

struct pbl_net__ipv6_ifaddr *pbl_net__ipv6_add_addr(struct pbl_net__if *nif,
                                                    const struct pbl_net_ipv6_addr *addr,
                                                    uint8_t dad_counter, uint32_t preferred_s,
                                                    uint32_t valid_s) {
  uint64_t now = pbl_net__now_ms();

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];

    if (ifa->state == PBL_NET__IPV6_ADDR_FREE) {
      *ifa = (struct pbl_net__ipv6_ifaddr){
        .addr = *addr,
        .state = PBL_NET__IPV6_ADDR_TENTATIVE,
        .dad_counter = dad_counter,
        .preferred_until_ms = prv_deadline(now, preferred_s),
        .valid_until_ms = prv_deadline(now, valid_s),
      };
      prv_update_filter(nif);
      return ifa;
    }
  }

  return nullptr;
}

void pbl_net__ipv6_del_addr(struct pbl_net__if *nif, struct pbl_net__ipv6_ifaddr *ifa) {
  pbl_net__tcp_addr_gone(&(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .ipv6 = ifa->addr});
  *ifa = (struct pbl_net__ipv6_ifaddr){0};
  prv_update_filter(nif);
  pbl_net__event(nif, PBL_NET_EVENT_IPV6);
}

struct pbl_net__ipv6_ifaddr *pbl_net__ipv6_find_addr(struct pbl_net__if *nif,
                                                     const struct pbl_net_ipv6_addr *addr) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];

    if (ifa->state != PBL_NET__IPV6_ADDR_FREE && pbl_net__ipv6_eq(&ifa->addr, addr)) {
      return ifa;
    }
  }

  return nullptr;
}

const struct pbl_net_ipv6_addr *pbl_net__ipv6_link_local(const struct pbl_net__if *nif) {
  const struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[0];

  return prv_usable(ifa) && pbl_net__ipv6_is_link_local(&ifa->addr) ? &ifa->addr : nullptr;
}

void pbl_net__ipv6_link_up(struct pbl_net__if *nif) {
  struct pbl_net_ipv6_addr ll;
  uint8_t counter = 0U;

  pbl_net__nd_reset(nif);
  pbl_net__mld_reset(nif);
  memset(nif->ipv6_addrs, 0, sizeof(nif->ipv6_addrs));
  nif->ipv6_hop_limit = HOP_LIMIT;
  nif->ipv6_mtu = nif->mtu;

  while (!pbl_net__ipv6_make_addr(nif, s_link_local_prefix, counter, &ll)) {
    counter++;
  }

  (void)pbl_net__ipv6_add_addr(nif, &ll, counter, UINT32_MAX, UINT32_MAX);
}

// Simplified RFC 6724: the link-local address for link-local and multicast destinations, else a
// preferred one of the same prefix, else any preferred, else any usable
int pbl_net__ipv6_select_src(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst,
                             struct pbl_net_ipv6_addr *src) {
  const struct pbl_net__ipv6_ifaddr *best = nullptr;
  int best_score = 0;

  // An address of the stack: from itself
  if (nif->loopback) {
    *src = *dst;
    return 0;
  }

  if (pbl_net__ipv6_is_link_local(dst) ||
      (pbl_net__ipv6_is_mcast(dst) && (dst->b[1] & 0x0FU) <= 2U)) {
    const struct pbl_net_ipv6_addr *ll = pbl_net__ipv6_link_local(nif);

    if (ll == nullptr) {
      return -EADDRNOTAVAIL;
    }
    *src = *ll;
    return 0;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    const struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];
    int score;

    if (!prv_usable(ifa) || pbl_net__ipv6_is_link_local(&ifa->addr)) {
      continue;
    }

    score = 1 + (ifa->state == PBL_NET__IPV6_ADDR_PREFERRED ? 2 : 0) +
            (prv_same_prefix(&ifa->addr, dst) ? 1 : 0);
    if (score > best_score) {
      best = ifa;
      best_score = score;
    }
  }

  if (best == nullptr) {
    return -EADDRNOTAVAIL;
  }

  *src = best->addr;

  return 0;
}

uint16_t pbl_net__ipv6_cksum(const struct pbl_net_ipv6_addr *src,
                             const struct pbl_net_ipv6_addr *dst, uint8_t proto, const void *data,
                             size_t len) {
  uint8_t tail[8] = {0};
  uint32_t sum;

  pbl_put_be32((uint32_t)len, tail);
  tail[7] = proto;

  sum = pbl_net__cksum_add(0U, src->b, sizeof(src->b));
  sum = pbl_net__cksum_add(sum, dst->b, sizeof(dst->b));
  sum = pbl_net__cksum_add(sum, tail, sizeof(tail));
  sum = pbl_net__cksum_add(sum, data, len);

  return pbl_net__cksum_finish(sum);
}

// Not one of our addresses either, but for those still checked: a node holding one defends it
// with an advertisement from it
static bool prv_martian_src(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *src) {
  const struct pbl_net__ipv6_ifaddr *ifa = pbl_net__ipv6_find_addr(nif, src);

  return pbl_net__ipv6_is_mcast(src) || prv_is_loopback(src) || prv_is_v4_mapped(src) ||
         (ifa != nullptr && ifa->state != PBL_NET__IPV6_ADDR_TENTATIVE);
}

// All nodes, or the solicited-node group of one of our addresses
static bool prv_joined(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *g) {
  if (pbl_net__ipv6_eq(g, &s_all_nodes)) {
    return true;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    const struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];
    struct pbl_net_ipv6_addr sn;

    if (ifa->state != PBL_NET__IPV6_ADDR_FREE) {
      pbl_net__ipv6_solicited_node(&ifa->addr, &sn);
      if (pbl_net__ipv6_eq(g, &sn)) {
        return true;
      }
    }
  }

  return false;
}

// Options of hop-by-hop and destination headers: padding and router alerts are known, unknown
// ones that ask to be skipped are skipped, the others drop the packet
static bool prv_options(struct pbl_net__rd *rd, bool hop_by_hop, struct pbl_net__ipv6_info *info) {
  while (pbl_net__rd_left(rd) > 0U) {
    uint8_t type = pbl_net__rd_u8(rd);
    uint8_t len;

    if (type == OPT_PAD1) {
      continue;
    }

    len = pbl_net__rd_u8(rd);
    if (!pbl_net__rd_skip(rd, len)) {
      return false;
    }

    if (type == OPT_ROUTER_ALT && len == 2U) {
      info->router_alert = info->router_alert || hop_by_hop;
    } else if (type != OPT_PADN && (type >> 6) != 0U) {
      return false;
    }
  }

  return pbl_net__rd_ok(rd);
}

void pbl_net__ipv6_input(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  uint32_t vtf = pbl_net__rd_be32(&rd);
  uint16_t payload_len = pbl_net__rd_be16(&rd);
  uint8_t next = pbl_net__rd_u8(&rd);
  struct pbl_net__ipv6_info info = {.hop_limit = pbl_net__rd_u8(&rd)};
  const uint8_t *src = pbl_net__rd_bytes(&rd, PBL_NET__IPV6_ADDR_LEN);
  const uint8_t *dst = pbl_net__rd_bytes(&rd, PBL_NET__IPV6_ADDR_LEN);
  const struct pbl_net__ipv6_ifaddr *ifa;

  if (!pbl_net__rd_ok(&rd) || (vtf >> 28) != IPV6_VERSION ||
      (size_t)payload_len > pbl_net__rd_left(&rd)) {
    goto drop;
  }

  memcpy(info.src.b, src, sizeof(info.src.b));
  memcpy(info.dst.b, dst, sizeof(info.dst.b));

  // From the stack itself on the loopback interface, to any of its addresses
  if (!nif->loopback && prv_martian_src(nif, &info.src)) {
    goto drop;
  }

  // Tentative addresses take nothing: their duplicate checks come to the solicited-node group
  ifa = pbl_net__ipv6_find_addr(nif, &info.dst);
  if (ifa == nullptr && nif->loopback) {
    struct pbl_net__if *owner = pbl_net__ipv6_owner(&info.dst, 0U);

    ifa = owner != nullptr ? pbl_net__ipv6_find_addr(owner, &info.dst) : nullptr;
  }
  if (ifa != nullptr) {
    if (!prv_usable(ifa)) {
      goto drop;
    }
  } else if (pbl_net__ipv6_is_mcast(&info.dst) && prv_joined(nif, &info.dst)) {
    info.mcast = true;
  } else {
    goto drop;
  }

  (void)pbl_net__buf_trim(b, PBL_NET__IPV6_HDR_LEN + (size_t)payload_len);
  info.pkt = pbl_net__buf_data(b);
  info.pkt_len = b->len;
  (void)pbl_net__buf_pull(b, PBL_NET__IPV6_HDR_LEN);

  // A short chain of extension headers: fragments and routing through us are not taken
  for (uint32_t n = 0U; n <= MAX_EXT_HDRS; n++) {
    size_t len;

    if (next == PBL_NET__IP_PROTO_ICMPV6) {
      pbl_net__icmpv6_input(nif, b, &info);
      return;
    }

    if (next == PBL_NET__IP_PROTO_UDP) {
      pbl_net__udp6_input(nif, b, &info);
      return;
    }

    if (next == PBL_NET__IP_PROTO_TCP) {
      pbl_net__tcp6_input(nif, b, &info);
      return;
    }

    if ((next == PBL_NET__IP_PROTO_HOPOPT && n != 0U) ||
        (next != PBL_NET__IP_PROTO_HOPOPT && next != PROTO_DSTOPTS && next != PROTO_ROUTING)) {
      break;
    }

    rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
    uint8_t hdr_next = pbl_net__rd_u8(&rd);
    len = ((size_t)pbl_net__rd_u8(&rd) + 1U) * 8U;
    if (!pbl_net__rd_ok(&rd) || len > b->len) {
      break;
    }

    rd = pbl_net__rd(&pbl_net__buf_data(b)[2], len - 2U);
    if (next == PROTO_ROUTING) {
      (void)pbl_net__rd_u8(&rd);
      if (pbl_net__rd_u8(&rd) != 0U) {
        break;
      }
    } else if (!prv_options(&rd, next == PBL_NET__IP_PROTO_HOPOPT, &info)) {
      break;
    }

    (void)pbl_net__buf_pull(b, len);
    next = hdr_next;
  }

drop:
  nif->stats.rx_dropped++;
  pbl_net__buf_free(b);
}

int pbl_net__ipv6_output(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                         const struct pbl_net_ipv6_addr *src, const struct pbl_net_ipv6_addr *dst,
                         uint8_t hop_limit, const struct pbl_net_ipv6_addr *next_hop) {
  struct pbl_net_ipv6_addr nh;
  size_t payload_len = b->len;
  uint8_t *h;
  int ret;

  if (payload_len + PBL_NET__IPV6_HDR_LEN > nif->ipv6_mtu) {
    ret = -EMSGSIZE;
    goto drop;
  }

  if (nif->loopback) {
    next_hop = dst;
  } else if (pbl_net__ipv6_is_mcast(dst)) {
    next_hop = nullptr;
  } else if (next_hop == nullptr) {
    ret = pbl_net__nd_next_hop(nif, dst, &nh);
    if (ret != 0) {
      goto drop;
    }
    next_hop = &nh;
  }

  h = pbl_net__buf_push(b, PBL_NET__IPV6_HDR_LEN);
  if (h == nullptr) {
    ret = -EMSGSIZE;
    goto drop;
  }

  pbl_put_be32(IPV6_VERSION << 28, &h[0]);
  pbl_put_be16((uint16_t)payload_len, &h[4]);
  h[6] = proto;
  h[7] = hop_limit != 0U ? hop_limit : nif->ipv6_hop_limit;
  memcpy(&h[8], src->b, PBL_NET__IPV6_ADDR_LEN);
  memcpy(&h[24], dst->b, PBL_NET__IPV6_ADDR_LEN);

  if (nif->loopback) {
    return nif->ops->send(nif, b);
  }

  if (next_hop == nullptr) {
    uint8_t mac[PBL_NET__MAC_LEN];

    prv_mcast_mac(dst, mac);
    return pbl_net__eth_output(nif, b, mac, PBL_NET__ETHERTYPE_IPV6);
  }

  return pbl_net__nd_output(nif, b, next_hop);

drop:
  nif->stats.tx_dropped++;
  pbl_net__buf_free(b);
  return ret;
}
