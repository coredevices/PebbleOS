/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "rd.h"

#include <string.h>

#include <pbl/util/size.h>

// MLDv2 (RFC 3810), as a listener of the solicited-node groups of our addresses and the groups
// sockets joined, in any-source mode, so switches that snoop MLD forward them to us. All-nodes is
// never reported.

#define MLD_QUERY        130U
#define MLD_REPORT       143U
#define MLD_V1_QUERY_LEN 24U
#define MLD_V2_QUERY_LEN 28U
#define HBH_LEN          8U
#define REPORT_HDR_LEN   8U
#define RECORD_LEN       20U

#define RECORD_MODE_IS_EXCLUDE   2U
#define RECORD_CHANGE_TO_INCLUDE 3U
#define RECORD_CHANGE_TO_EXCLUDE 4U

#define GROUPS_MAX (CONFIG_NET_IPV6_ADDRS + CONFIG_NET_MCAST_GROUPS)

static const struct pbl_net_ipv6_addr s_mld_routers = {
  {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x16}
};

void pbl_net__mld_reset(struct pbl_net__if *nif) {
  nif->mld_report_due = false;
}

static void prv_send(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *groups, size_t n,
                     uint8_t record_type) {
  const struct pbl_net_ipv6_addr *ll = pbl_net__ipv6_link_local(nif);
  struct pbl_net_ipv6_addr src = ll != nullptr ? *ll : (struct pbl_net_ipv6_addr){0};
  size_t icmp_len = REPORT_HDR_LEN + n * RECORD_LEN;
  struct pbl_net__buf *b;
  uint8_t *p;

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, HBH_LEN + icmp_len);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return;
  }

  // Hop-by-hop header with a router alert for MLD, padded; no controller checksums past it
  memset(p, 0, HBH_LEN + icmp_len);
  p[0] = PBL_NET__IP_PROTO_ICMPV6;
  p[2] = 5U;
  p[3] = 2U;
  p[6] = 1U;

  p += HBH_LEN;
  p[0] = MLD_REPORT;
  pbl_put_be16((uint16_t)n, &p[6]);
  for (size_t i = 0U; i < n; i++) {
    uint8_t *r = &p[REPORT_HDR_LEN + i * RECORD_LEN];

    r[0] = record_type;
    memcpy(&r[4], groups[i].b, PBL_NET__IPV6_ADDR_LEN);
  }
  pbl_put_be16(pbl_net__ipv6_cksum(&src, &s_mld_routers, PBL_NET__IP_PROTO_ICMPV6, p, icmp_len),
               &p[2]);

  (void)pbl_net__ipv6_output(nif, b, PBL_NET__IP_PROTO_HOPOPT, &src, &s_mld_routers, 1U, nullptr);
}

void pbl_net__mld_join(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *addr) {
  struct pbl_net_ipv6_addr g;

  pbl_net__ipv6_solicited_node(addr, &g);
  prv_send(nif, &g, 1U, RECORD_CHANGE_TO_EXCLUDE);
}

void pbl_net__mld_change(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *g, bool join) {
  prv_send(nif, g, 1U, join ? RECORD_CHANGE_TO_EXCLUDE : RECORD_CHANGE_TO_INCLUDE);
}

void pbl_net__mld_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const struct pbl_net__ipv6_info *ip) {
  // Queries come from a router on the link, with a router alert, and never travel further
  if ((b->len == MLD_V1_QUERY_LEN || b->len >= MLD_V2_QUERY_LEN) &&
      pbl_net__ipv6_is_link_local(&ip->src) && ip->hop_limit == 1U && ip->router_alert &&
      pbl_net__buf_data(b)[1] == 0U) {
    nif->mld_report_due = true;
  }

  pbl_net__buf_free(b);
}

static void prv_add(struct pbl_net_ipv6_addr *groups, size_t *n,
                    const struct pbl_net_ipv6_addr *g) {
  for (size_t j = 0U; j < *n; j++) {
    if (pbl_net__ipv6_eq(&groups[j], g)) {
      return;
    }
  }
  groups[(*n)++] = *g;
}

void pbl_net__mld_tick(struct pbl_net__if *nif) {
  struct pbl_net_ipv6_addr groups[GROUPS_MAX];
  size_t n = 0U;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->groups); i++) {
    struct pbl_net__group *g = &nif->groups[i];

    if (g->family == PBL_NET_IPV6 && g->repeat) {
      g->repeat = false;
      if (!nif->mld_report_due && pbl_net__mcast_reported(g)) {
        pbl_net__mld_change(nif, &g->ipv6, true);
      }
    }
  }

  if (!nif->mld_report_due) {
    return;
  }

  nif->mld_report_due = false;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->groups); i++) {
    const struct pbl_net__group *g = &nif->groups[i];

    if (g->family == PBL_NET_IPV6 && pbl_net__mcast_reported(g)) {
      prv_add(groups, &n, &g->ipv6);
    }
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    struct pbl_net_ipv6_addr g;

    if (nif->ipv6_addrs[i].state == PBL_NET__IPV6_ADDR_FREE) {
      continue;
    }

    pbl_net__ipv6_solicited_node(&nif->ipv6_addrs[i].addr, &g);
    prv_add(groups, &n, &g);
  }

  if (n > 0U) {
    prv_send(nif, groups, n, RECORD_MODE_IS_EXCLUDE);
  }
}
