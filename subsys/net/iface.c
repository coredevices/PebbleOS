/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"

#include <string.h>

#include <pbl/util/size.h>

struct pbl_net__if pbl_net__ifs[CONFIG_NET_IFACES];

void pbl_net__if_reset(void) {
  memset(pbl_net__ifs, 0, sizeof(pbl_net__ifs));
}

struct pbl_net__if *pbl_net__if_add(const struct pbl_net__if_ops *ops, void *ctx,
                                    const uint8_t mac[PBL_NET__MAC_LEN], uint16_t mtu) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__ifs); i++) {
    struct pbl_net__if *nif = &pbl_net__ifs[i];

    if (nif->index == 0U) {
      *nif = (struct pbl_net__if){
        .ops = ops,
        .ctx = ctx,
        .mtu = mtu,
        .index = (uint8_t)(i + 1U),
        .metric = PBL_NET_METRIC_DEFAULT,
      };
      memcpy(nif->mac, mac, PBL_NET__MAC_LEN);
      return nif;
    }
  }

  return nullptr;
}

struct pbl_net__if *pbl_net__if_get(uint8_t index) {
  if (index == 0U || index > PBL_ARRAY_SIZE(pbl_net__ifs) || pbl_net__ifs[index - 1U].index == 0U) {
    return nullptr;
  }

  return &pbl_net__ifs[index - 1U];
}

struct pbl_net__if *pbl_net__if_loopback(void) {
  PBL_NET__IF_FOREACH(nif) {
    if (nif->loopback) {
      return nif;
    }
  }

  return nullptr;
}

static uint8_t prv_ipv4_match(const struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *dst) {
  uint8_t len = 0U;

  for (size_t i = 0U; i < sizeof(dst->b); i++) {
    if (((dst->b[i] ^ nif->ipv4_addr.b[i]) & nif->ipv4_mask.b[i]) != 0U) {
      return 0U;
    }
    for (uint8_t bit = 0x80U; bit != 0U && (nif->ipv4_mask.b[i] & bit) != 0U; bit >>= 1) {
      len++;
    }
  }

  return len;
}

// Whether @p nif is a better choice than @p best, both fit: one whose link is up, then the one of
// the lowest metric, then the first
static bool prv_better(const struct pbl_net__if *nif, const struct pbl_net__if *best) {
  if (best == nullptr || nif->link_up != best->link_up) {
    return best == nullptr || nif->link_up;
  }

  return nif->metric < best->metric;
}

struct pbl_net__if *pbl_net__ipv4_route(const struct pbl_net_ipv4_addr *dst) {
  struct pbl_net__if *on_link = nullptr, *via_gw = nullptr, *any = nullptr, *none = nullptr;
  uint8_t on_link_len = 0U;

  // To an address of the stack
  if (pbl_net__ipv4_owner(dst) != nullptr && pbl_net__if_loopback() != nullptr) {
    return pbl_net__if_loopback();
  }

  PBL_NET__IF_FOREACH(nif) {
    uint8_t len;

    if (nif->loopback) {
      continue;
    }

    // Without an address it is still where a packet would have gone: the caller says why not
    if (!nif->ipv4_set) {
      none = prv_better(nif, none) ? nif : none;
      continue;
    }

    len = prv_ipv4_match(nif, dst);
    if (len > on_link_len || (len != 0U && len == on_link_len && prv_better(nif, on_link))) {
      on_link = nif;
      on_link_len = len;
    }
    // Its peer is the way to everything
    if ((nif->p2p || nif->ipv4_gw.b[0] != 0U) && prv_better(nif, via_gw)) {
      via_gw = nif;
    }
    if (prv_better(nif, any)) {
      any = nif;
    }
  }

  if (on_link != nullptr) {
    return on_link;
  }
  if (via_gw != nullptr) {
    return via_gw;
  }

  return any != nullptr ? any : none;
}

struct pbl_net__if *pbl_net__ipv4_owner(const struct pbl_net_ipv4_addr *addr) {
  PBL_NET__IF_FOREACH(nif) {
    if (!nif->ipv4_set) {
      continue;
    }
    // The whole network of the loopback interface is its own
    if (nif->loopback ? prv_ipv4_match(nif, addr) != 0U
                      : memcmp(nif->ipv4_addr.b, addr->b, sizeof(addr->b)) == 0) {
      return nif;
    }
  }

  return nullptr;
}

struct pbl_net__if *pbl_net__ipv6_route(const struct pbl_net_ipv6_addr *dst, uint8_t scope) {
  struct pbl_net__if *on_link = nullptr, *via_router = nullptr, *any = nullptr;
  // Of the link only: link-local addresses and the groups of interface and link scope
  bool link = pbl_net__ipv6_is_link_local(dst) ||
              (pbl_net__ipv6_is_mcast(dst) && (dst->b[1] & 0x0FU) <= 2U);

  if (pbl_net__ipv6_owner(dst, scope) != nullptr && pbl_net__if_loopback() != nullptr) {
    return pbl_net__if_loopback();
  }

  if (scope != 0U) {
    return pbl_net__if_get(scope);
  }

  PBL_NET__IF_FOREACH(nif) {
    if (nif->loopback) {
      continue;
    }
    if (!link && pbl_net__nd_on_link(nif, dst) && prv_better(nif, on_link)) {
      on_link = nif;
    }
    if (!link && pbl_net__nd_has_router(nif) && prv_better(nif, via_router)) {
      via_router = nif;
    }
    if (prv_better(nif, any)) {
      any = nif;
    }
  }

  if (on_link != nullptr) {
    return on_link;
  }

  return via_router != nullptr ? via_router : any;
}

struct pbl_net__if *pbl_net__ipv6_owner(const struct pbl_net_ipv6_addr *addr, uint8_t scope) {
  if (scope != 0U) {
    struct pbl_net__if *nif = pbl_net__if_get(scope);

    return nif != nullptr && pbl_net__ipv6_find_addr(nif, addr) != nullptr ? nif : nullptr;
  }

  PBL_NET__IF_FOREACH(nif) {
    if (pbl_net__ipv6_find_addr(nif, addr) != nullptr) {
      return nif;
    }
  }

  return nullptr;
}

struct pbl_net__if *pbl_net__route(const struct pbl_net_sockaddr *dst) {
  if (pbl_net__owner(dst) != nullptr && pbl_net__if_loopback() != nullptr) {
    return pbl_net__if_loopback();
  }

  if (dst->scope != 0U) {
    return pbl_net__if_get(dst->scope);
  }

  return dst->family == PBL_NET_IPV4 ? pbl_net__ipv4_route(&dst->ipv4)
                                     : pbl_net__ipv6_route(&dst->ipv6, dst->scope);
}

struct pbl_net__if *pbl_net__owner(const struct pbl_net_sockaddr *addr) {
  return addr->family == PBL_NET_IPV4 ? pbl_net__ipv4_owner(&addr->ipv4)
                                      : pbl_net__ipv6_owner(&addr->ipv6, addr->scope);
}

bool pbl_net__is_loopback(const struct pbl_net_sockaddr *addr) {
  static const struct pbl_net_ipv6_addr s_lo = {.b = {[PBL_NET__IPV6_ADDR_LEN - 1U] = 1U}};

  return addr->family == PBL_NET_IPV4 ? addr->ipv4.b[0] == 127U
                                      : memcmp(addr->ipv6.b, s_lo.b, sizeof(s_lo.b)) == 0;
}

bool pbl_net__if_sends_from(const struct pbl_net__if *nif, const struct pbl_net_sockaddr *addr) {
  const struct pbl_net__if *owner =
      addr->family == PBL_NET_IPV4
          ? pbl_net__ipv4_owner(&addr->ipv4)
          : pbl_net__ipv6_owner(&addr->ipv6, nif->loopback ? 0U : nif->index);

  return owner != nullptr && (nif->loopback || owner == nif);
}
