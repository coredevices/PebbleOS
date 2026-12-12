/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"

#include <errno.h>
#include <string.h>

#include <pbl/util/size.h>

// Groups that sockets joined: let through the controller's filter, and reported to the routers on
// the link, with IGMP or MLD, so that they and switches that snoop forward their traffic to us.

#define FILTER_MAX (2U + CONFIG_NET_IPV6_ADDRS + CONFIG_NET_MCAST_GROUPS)

static const struct pbl_net_ipv6_addr s_all_nodes = {
  {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01}
};

static const struct pbl_net_ipv4_addr s_all_hosts = {{224, 0, 0, 1}};

static void prv_mac4(const struct pbl_net_ipv4_addr *g, uint8_t mac[PBL_NET__MAC_LEN]) {
  mac[0] = 0x01U;
  mac[1] = 0x00U;
  mac[2] = 0x5EU;
  mac[3] = g->b[1] & 0x7FU;
  mac[4] = g->b[2];
  mac[5] = g->b[3];
}

void pbl_net__ipv4_mcast_mac(const struct pbl_net_ipv4_addr *g, uint8_t mac[PBL_NET__MAC_LEN]) {
  prv_mac4(g, mac);
}

bool pbl_net__ipv4_is_mcast(const struct pbl_net_ipv4_addr *a) {
  return (a->b[0] & 0xF0U) == 0xE0U;
}

// All nodes, the solicited-node group of each address, tentative ones too, all hosts, and the
// groups joined; a MAC address once, however many groups map to it
void pbl_net__mcast_update_filter(struct pbl_net__if *nif) {
  uint8_t macs[FILTER_MAX][PBL_NET__MAC_LEN];
  uint8_t mac[PBL_NET__MAC_LEN];
  size_t n = 0U;

  for (size_t i = 0U; i < 2U + PBL_ARRAY_SIZE(nif->ipv6_addrs) + PBL_ARRAY_SIZE(nif->groups); i++) {
    bool dup = false;

    if (i == 0U) {
      pbl_net__ipv6_mcast_mac(&s_all_nodes, mac);
    } else if (i == 1U) {
      prv_mac4(&s_all_hosts, mac);
    } else if (i < 2U + PBL_ARRAY_SIZE(nif->ipv6_addrs)) {
      const struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i - 2U];
      struct pbl_net_ipv6_addr g;

      if (ifa->state == PBL_NET__IPV6_ADDR_FREE) {
        continue;
      }
      pbl_net__ipv6_solicited_node(&ifa->addr, &g);
      pbl_net__ipv6_mcast_mac(&g, mac);
    } else {
      const struct pbl_net__group *g = &nif->groups[i - 2U - PBL_ARRAY_SIZE(nif->ipv6_addrs)];

      if (g->refs == 0U) {
        continue;
      }
      if (g->family == PBL_NET_IPV4) {
        prv_mac4(&g->ipv4, mac);
      } else {
        pbl_net__ipv6_mcast_mac(&g->ipv6, mac);
      }
    }

    for (size_t j = 0U; j < n && !dup; j++) {
      dup = memcmp(macs[j], mac, PBL_NET__MAC_LEN) == 0;
    }
    if (!dup) {
      memcpy(macs[n++], mac, PBL_NET__MAC_LEN);
    }
  }

  nif->ops->set_filter(nif, macs, n);
}

static bool prv_match(const struct pbl_net__group *g, const struct pbl_net_sockaddr *a) {
  if (g->refs == 0U || g->family != a->family) {
    return false;
  }

  return a->family == PBL_NET_IPV4 ? memcmp(g->ipv4.b, a->ipv4.b, 4U) == 0
                                   : pbl_net__ipv6_eq(&g->ipv6, &a->ipv6);
}

int pbl_net__mcast_find(const struct pbl_net__if *nif, const struct pbl_net_sockaddr *a) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->groups); i++) {
    if (prv_match(&nif->groups[i], a)) {
      return (int)i;
    }
  }

  return -ENOENT;
}

bool pbl_net__mcast_joined4(const struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *g) {
  return memcmp(g->b, s_all_hosts.b, 4U) == 0 ||
         pbl_net__mcast_find(nif, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .ipv4 = *g}) >=
             0;
}

bool pbl_net__mcast_joined6(const struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *g) {
  return pbl_net__mcast_find(nif, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .ipv6 = *g}) >=
         0;
}

// Every group is in the reports, but all hosts and all nodes, which every router knows we are in
bool pbl_net__mcast_reported(const struct pbl_net__group *g) {
  return g->refs != 0U && (g->family == PBL_NET_IPV4 ? memcmp(g->ipv4.b, s_all_hosts.b, 4U) != 0
                                                     : !pbl_net__ipv6_eq(&g->ipv6, &s_all_nodes));
}

static void prv_change(struct pbl_net__if *nif, struct pbl_net__group *g, bool join) {
  if (!pbl_net__mcast_reported(g)) {
    return;
  }

  if (g->family == PBL_NET_IPV4) {
    pbl_net__igmp_change(nif, &g->ipv4, join);
  } else {
    pbl_net__mld_change(nif, &g->ipv6, join);
  }
}

int pbl_net__mcast_join(struct pbl_net__if *nif, const struct pbl_net_sockaddr *a) {
  struct pbl_net__group *g = nullptr;
  int i = pbl_net__mcast_find(nif, a);

  if (i >= 0) {
    nif->groups[i].refs++;
    return i;
  }

  for (size_t j = 0U; j < PBL_ARRAY_SIZE(nif->groups) && g == nullptr; j++) {
    if (nif->groups[j].refs == 0U) {
      g = &nif->groups[j];
      i = (int)j;
    }
  }
  if (g == nullptr) {
    return -ENOBUFS;
  }

  *g = (struct pbl_net__group){.family = a->family, .refs = 1U};
  if (a->family == PBL_NET_IPV4) {
    g->ipv4 = a->ipv4;
  } else {
    g->ipv6 = a->ipv6;
  }
  pbl_net__mcast_update_filter(nif);
  // Unsolicited reports go twice, in case one is lost (RFC 3376 5.1, RFC 3810 6.1)
  prv_change(nif, g, true);
  g->repeat = true;

  return i;
}

void pbl_net__mcast_leave(struct pbl_net__if *nif, int i) {
  struct pbl_net__group *g = &nif->groups[i];

  if (--g->refs != 0U) {
    return;
  }

  g->refs = 1U;
  prv_change(nif, g, false);
  *g = (struct pbl_net__group){0};
  pbl_net__mcast_update_filter(nif);
}

void pbl_net__mcast_rejoin(struct pbl_net__if *nif, uint8_t family) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->groups); i++) {
    struct pbl_net__group *g = &nif->groups[i];

    if (g->refs != 0U && g->family == family) {
      prv_change(nif, g, true);
      g->repeat = true;
    }
  }
}
