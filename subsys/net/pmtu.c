/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"

#include <string.h>

#include <pbl/util/size.h>

// Path MTUs (RFC 1191, RFC 8201): lowered by the errors of routers that could not forward a packet
// of ours, per destination, never below a floor, and forgotten after a while so that a path that
// grew is found again.

#define PMTU_EXPIRE_MS (10U * 60U * 1000U)
// IPv6 links carry at least 1280 bytes; IPv4 errors claiming less than 552 are not believed
#define PMTU_MIN_IPV4 552U

struct prv_entry {
  struct pbl_net_sockaddr dst;
  uint16_t mtu;
  uint64_t until_ms;
};

static struct prv_entry s_entries[CONFIG_NET_PMTU_ENTRIES];

void pbl_net__pmtu_reset(void) {
  memset(s_entries, 0, sizeof(s_entries));
}

static uint16_t prv_link_mtu(const struct pbl_net__if *nif, uint8_t family) {
  return family == PBL_NET_IPV4 ? nif->mtu : nif->ipv6_mtu;
}

static bool prv_match(const struct prv_entry *e, const struct pbl_net_sockaddr *dst) {
  if (e->mtu == 0U || e->dst.family != dst->family) {
    return false;
  }

  return dst->family == PBL_NET_IPV4 ? memcmp(e->dst.ipv4.b, dst->ipv4.b, 4U) == 0
                                     : pbl_net__ipv6_eq(&e->dst.ipv6, &dst->ipv6);
}

uint16_t pbl_net__pmtu(const struct pbl_net__if *nif, const struct pbl_net_sockaddr *dst) {
  uint16_t link = prv_link_mtu(nif, dst->family);
  uint64_t now = pbl_net__now_ms();

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_entries); i++) {
    struct prv_entry *e = &s_entries[i];

    if (prv_match(e, dst)) {
      if (now >= e->until_ms) {
        e->mtu = 0U;
        break;
      }
      return PBL_MIN(e->mtu, link);
    }
  }

  return link;
}

bool pbl_net__pmtu_update(struct pbl_net__if *nif, const struct pbl_net_sockaddr *dst,
                          uint32_t mtu) {
  uint16_t floor = dst->family == PBL_NET_IPV4 ? PMTU_MIN_IPV4 : PBL_NET__IPV6_MIN_MTU;
  struct prv_entry *slot = nullptr;
  uint64_t now = pbl_net__now_ms();

  mtu = PBL_MAX(mtu, floor);
  if (mtu >= pbl_net__pmtu(nif, dst)) {
    return false;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_entries); i++) {
    struct prv_entry *e = &s_entries[i];

    if (prv_match(e, dst)) {
      slot = e;
      break;
    }
    // A free one, else the one that expires first
    if (slot == nullptr || (slot->mtu != 0U && (e->mtu == 0U || e->until_ms < slot->until_ms))) {
      slot = e;
    }
  }

  slot->dst = (struct pbl_net_sockaddr){.family = dst->family};
  if (dst->family == PBL_NET_IPV4) {
    slot->dst.ipv4 = dst->ipv4;
  } else {
    slot->dst.ipv6 = dst->ipv6;
  }
  slot->mtu = (uint16_t)mtu;
  slot->until_ms = now + PMTU_EXPIRE_MS;
  nif->stats.pmtu_updates++;

  return true;
}
