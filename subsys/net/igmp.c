/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "cksum.h"
#include "net_private.h"

#include <string.h>

#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

// IGMPv3 (RFC 3376), as a member of the IPv4 groups sockets joined, in any-source mode, and IGMPv2
// (RFC 2236) while a router of that version is heard on the link, as RFC 3376 7.2.1 asks. Queries
// are answered on the next tick with every group, at most once a second however many come.

#define IGMP_QUERY     0x11U
#define IGMP_V2_REPORT 0x16U
#define IGMP_V2_LEAVE  0x17U
#define IGMP_V3_REPORT 0x22U

#define IGMP_V2_LEN       8U
#define IGMP_V3_QUERY_LEN 12U
#define REPORT_HDR_LEN    8U
#define RECORD_LEN        8U

#define RECORD_MODE_IS_EXCLUDE   2U
#define RECORD_CHANGE_TO_INCLUDE 3U
#define RECORD_CHANGE_TO_EXCLUDE 4U

// Older Version Querier Present Timeout: robustness 2 times a query interval of 125 s, plus a
// query response interval of 10 s
#define V2_QUERIER_MS 260000U

static const struct pbl_net_ipv4_addr s_v3_routers = {{224, 0, 0, 22}};
static const struct pbl_net_ipv4_addr s_all_routers = {{224, 0, 0, 2}};

static bool prv_v2(const struct pbl_net__if *nif) {
  return nif->igmp_v2_until != 0U && pbl_net__now_ms() < nif->igmp_v2_until;
}

static void prv_send(struct pbl_net__if *nif, const void *msg, size_t len,
                     const struct pbl_net_ipv4_addr *dst) {
  struct pbl_net__buf *b;
  uint8_t *p;

  if (!nif->ipv4_set || !nif->link_up) {
    return;
  }

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, len);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return;
  }

  memcpy(p, msg, len);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, p, len)), &p[2]);

  (void)pbl_net__ipv4_output_igmp(nif, b, dst);
}

static void prv_v2_send(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *g, bool join) {
  uint8_t msg[IGMP_V2_LEN] = {join ? IGMP_V2_REPORT : IGMP_V2_LEAVE};

  memcpy(&msg[4], g->b, 4U);
  prv_send(nif, msg, sizeof(msg), join ? g : &s_all_routers);
}

static void prv_v3_send(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *groups, size_t n,
                        uint8_t record_type) {
  uint8_t msg[REPORT_HDR_LEN + CONFIG_NET_MCAST_GROUPS * RECORD_LEN] = {IGMP_V3_REPORT};

  pbl_put_be16((uint16_t)n, &msg[6]);
  for (size_t i = 0U; i < n; i++) {
    uint8_t *r = &msg[REPORT_HDR_LEN + i * RECORD_LEN];

    r[0] = record_type;
    memcpy(&r[4], groups[i].b, 4U);
  }

  prv_send(nif, msg, REPORT_HDR_LEN + n * RECORD_LEN, &s_v3_routers);
}

void pbl_net__igmp_link_up(struct pbl_net__if *nif) {
  nif->igmp_report_due = false;
  nif->igmp_v2_until = 0U;
  // The groups are reported to the new link by the next tick with an address
  nif->igmp_had_addr = false;
}

void pbl_net__igmp_change(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *g, bool join) {
  if (prv_v2(nif)) {
    prv_v2_send(nif, g, join);
  } else {
    prv_v3_send(nif, g, 1U, join ? RECORD_CHANGE_TO_EXCLUDE : RECORD_CHANGE_TO_INCLUDE);
  }
}

void pbl_net__igmp_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv4_info *ip) {
  const uint8_t *p = pbl_net__buf_data(b);

  // Queries come from a router on the link, never further, to all hosts or to a group of ours
  if (b->len >= IGMP_V2_LEN && p[0] == IGMP_QUERY && ip->ttl == 1U && ip->mcast &&
      pbl_net__cksum_finish(pbl_net__cksum_add(0U, p, b->len)) == 0U &&
      (b->len == IGMP_V2_LEN || b->len >= IGMP_V3_QUERY_LEN)) {
    // An IGMPv2 router: its version is spoken until it is no longer heard
    if (b->len == IGMP_V2_LEN) {
      nif->igmp_v2_until = pbl_net__now_ms() + V2_QUERIER_MS;
    }
    nif->igmp_report_due = true;
  }

  pbl_net__buf_free(b);
}

void pbl_net__igmp_tick(struct pbl_net__if *nif) {
  struct pbl_net_ipv4_addr groups[CONFIG_NET_MCAST_GROUPS];
  size_t n = 0U;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->groups); i++) {
    struct pbl_net__group *g = &nif->groups[i];

    if (g->family != PBL_NET_IPV4 || !pbl_net__mcast_reported(g)) {
      continue;
    }
    if (g->repeat && !nif->igmp_report_due) {
      pbl_net__igmp_change(nif, &g->ipv4, true);
    }
    g->repeat = false;
    groups[n++] = g->ipv4;
  }

  // An address taken, after none, or kept on a new link: the groups are reported anew, and again
  // on the next tick
  if (nif->ipv4_set != nif->igmp_had_addr) {
    nif->igmp_had_addr = nif->ipv4_set;
    if (nif->igmp_had_addr) {
      pbl_net__mcast_rejoin(nif, PBL_NET_IPV4);
    }
  }

  if (!nif->igmp_report_due) {
    return;
  }
  nif->igmp_report_due = false;

  if (prv_v2(nif)) {
    for (size_t i = 0U; i < n; i++) {
      prv_v2_send(nif, &groups[i], true);
    }
  } else if (n > 0U) {
    prv_v3_send(nif, groups, n, RECORD_MODE_IS_EXCLUDE);
  }
}
