/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DECLARE(net, CONFIG_NET_LOG_LEVEL);

#define ARP_HTYPE_ETHERNET 1U
#define ARP_OP_REQUEST     1U
#define ARP_OP_REPLY       2U
#define ARP_LEN            28U

#define REACHABLE_MS 60000U
#define RETRY_MS     1000U
#define MAX_REQUESTS 3U

enum prv_state {
  STATE_FREE,
  STATE_INCOMPLETE,
  STATE_REACHABLE,
};

struct pbl_net__arp_entry {
  uint8_t state;
  uint8_t requests;
  struct pbl_net_ipv4_addr ip;
  uint8_t mac[PBL_NET__MAC_LEN];
  uint64_t time_ms;
  struct pbl_net__buf *pending;
};

static struct pbl_net__arp_entry s_cache[CONFIG_NET_ARP_ENTRIES];

static const uint8_t s_broadcast[PBL_NET__MAC_LEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const uint8_t s_zero_mac[PBL_NET__MAC_LEN] = {0};
static const struct pbl_net_ipv4_addr s_zero_ip;

static bool prv_ip_eq(const struct pbl_net_ipv4_addr *a, const struct pbl_net_ipv4_addr *b) {
  return memcmp(a->b, b->b, sizeof(a->b)) == 0;
}

static void prv_free(struct pbl_net__arp_entry *e) {
  pbl_net__buf_free(e->pending);
  *e = (struct pbl_net__arp_entry){0};
}

void pbl_net__arp_reset(void) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_cache); i++) {
    prv_free(&s_cache[i]);
  }
}

static struct pbl_net__arp_entry *prv_find(const struct pbl_net_ipv4_addr *ip) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_cache); i++) {
    if (s_cache[i].state != STATE_FREE && prv_ip_eq(&s_cache[i].ip, ip)) {
      return &s_cache[i];
    }
  }

  return nullptr;
}

// A free entry, else the oldest resolved one: pending resolutions are never evicted for new ones,
// so a flood of addresses to resolve cannot push out the ones in progress
static struct pbl_net__arp_entry *prv_alloc(void) {
  struct pbl_net__arp_entry *oldest = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_cache); i++) {
    struct pbl_net__arp_entry *e = &s_cache[i];

    if (e->state == STATE_FREE) {
      return e;
    }
    if (e->state == STATE_REACHABLE && (oldest == nullptr || e->time_ms < oldest->time_ms)) {
      oldest = e;
    }
  }

  if (oldest != nullptr) {
    prv_free(oldest);
  }

  return oldest;
}

static int prv_send(struct pbl_net__if *nif, uint16_t op, const struct pbl_net_ipv4_addr *spa,
                    const uint8_t tha[PBL_NET__MAC_LEN], const struct pbl_net_ipv4_addr *tpa,
                    const uint8_t dst[PBL_NET__MAC_LEN]) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  uint8_t *p;

  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return -ENOBUFS;
  }

  p = pbl_net__buf_put(b, ARP_LEN);
  pbl_put_be16(ARP_HTYPE_ETHERNET, &p[0]);
  pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &p[2]);
  p[4] = PBL_NET__MAC_LEN;
  p[5] = sizeof(tpa->b);
  pbl_put_be16(op, &p[6]);
  memcpy(&p[8], nif->mac, PBL_NET__MAC_LEN);
  memcpy(&p[14], spa->b, sizeof(spa->b));
  memcpy(&p[18], tha, PBL_NET__MAC_LEN);
  memcpy(&p[24], tpa->b, sizeof(tpa->b));

  return pbl_net__eth_output(nif, b, dst, PBL_NET__ETHERTYPE_ARP);
}

int pbl_net__arp_request(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *spa,
                         const struct pbl_net_ipv4_addr *tpa) {
  return prv_send(nif, ARP_OP_REQUEST, spa, s_zero_mac, tpa, s_broadcast);
}

static void prv_resolved(struct pbl_net__if *nif, struct pbl_net__arp_entry *e,
                         const uint8_t *mac) {
  struct pbl_net__buf *pending = e->pending;

  memcpy(e->mac, mac, PBL_NET__MAC_LEN);
  e->state = STATE_REACHABLE;
  e->time_ms = pbl_net__now_ms();
  e->pending = nullptr;

  if (pending != nullptr) {
    (void)pbl_net__eth_output(nif, pending, e->mac, PBL_NET__ETHERTYPE_IPV4);
  }
}

static bool prv_valid_sender(const struct pbl_net__if *nif, const uint8_t *sha,
                             const struct pbl_net_ipv4_addr *spa) {
  return (sha[0] & 0x01U) == 0U && memcmp(sha, s_zero_mac, PBL_NET__MAC_LEN) != 0 &&
         spa->b[0] != 0U && spa->b[0] != 127U && spa->b[0] < 224U &&
         !pbl_net__ipv4_is_broadcast(nif, spa);
}

void pbl_net__arp_input(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  uint16_t htype = pbl_net__rd_be16(&rd);
  uint16_t ptype = pbl_net__rd_be16(&rd);
  uint8_t hlen = pbl_net__rd_u8(&rd);
  uint8_t plen = pbl_net__rd_u8(&rd);
  uint16_t op = pbl_net__rd_be16(&rd);
  const uint8_t *sha = pbl_net__rd_bytes(&rd, PBL_NET__MAC_LEN);
  const uint8_t *spa_b = pbl_net__rd_bytes(&rd, 4U);
  (void)pbl_net__rd_bytes(&rd, PBL_NET__MAC_LEN);
  const uint8_t *tpa_b = pbl_net__rd_bytes(&rd, 4U);
  struct pbl_net_ipv4_addr spa, tpa;
  struct pbl_net__arp_entry *e;
  bool for_us;

  if (!pbl_net__rd_ok(&rd) || htype != ARP_HTYPE_ETHERNET || ptype != PBL_NET__ETHERTYPE_IPV4 ||
      hlen != PBL_NET__MAC_LEN || plen != 4U || (op != ARP_OP_REQUEST && op != ARP_OP_REPLY)) {
    goto drop;
  }

  memcpy(spa.b, spa_b, sizeof(spa.b));
  memcpy(tpa.b, tpa_b, sizeof(tpa.b));

  // Others than us using or probing an address DHCP offered
  if (memcmp(sha, nif->mac, PBL_NET__MAC_LEN) != 0) {
    pbl_net__dhcp_arp(nif, &spa, &tpa, op == ARP_OP_REQUEST);
  }

  if (pbl_net__ipv4ll_arp_input(nif, op == ARP_OP_REQUEST, sha, &spa, &tpa)) {
    goto drop;
  }

  // Without an address, only requests made before it went are completed, so what waits on them
  // still leaves
  if (!nif->ipv4_set) {
    e = prv_valid_sender(nif, sha, &spa) ? prv_find(&spa) : nullptr;
    if (e != nullptr && e->state == STATE_INCOMPLETE) {
      prv_resolved(nif, e, sha);
    }
    goto drop;
  }

  if (prv_ip_eq(&spa, &nif->ipv4_addr)) {
    if (memcmp(sha, nif->mac, PBL_NET__MAC_LEN) != 0) {
      nif->stats.arp_conflicts++;
      PBL_LOG_WRN("IPv4 address conflict");
    }
    goto drop;
  }

  // A probe for our address (RFC 5227) is answered, so the host checking it leaves it to us. It
  // names no sender address to learn
  if (op == ARP_OP_REQUEST && memcmp(spa.b, s_zero_ip.b, sizeof(spa.b)) == 0 &&
      prv_ip_eq(&tpa, &nif->ipv4_addr)) {
    if ((sha[0] & 0x01U) == 0U && memcmp(sha, s_zero_mac, PBL_NET__MAC_LEN) != 0) {
      (void)prv_send(nif, ARP_OP_REPLY, &nif->ipv4_addr, sha, &spa,
                     nif->ipv4_ll ? s_broadcast : sha);
    }
    goto drop;
  }

  if (!prv_valid_sender(nif, sha, &spa)) {
    goto drop;
  }

  for_us = prv_ip_eq(&tpa, &nif->ipv4_addr);
  e = prv_find(&spa);

  // An entry is created or changed by a packet for us, or completes a request of ours: others
  // seen on the wire cannot redirect our traffic
  if (e != nullptr && e->state == STATE_INCOMPLETE) {
    prv_resolved(nif, e, sha);
  } else if (for_us) {
    if (e == nullptr) {
      e = prv_alloc();
    }
    if (e != nullptr) {
      e->ip = spa;
      prv_resolved(nif, e, sha);
    }
  }

  // Replies from a link-local address are broadcast (RFC 3927, section 2.5)
  if (for_us && op == ARP_OP_REQUEST) {
    (void)prv_send(nif, ARP_OP_REPLY, &nif->ipv4_addr, sha, &spa, nif->ipv4_ll ? s_broadcast : sha);
  }

drop:
  pbl_net__buf_free(b);
}

void pbl_net__arp_cancel(struct pbl_net__if *nif) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_cache); i++) {
    if (s_cache[i].state == STATE_INCOMPLETE) {
      nif->stats.tx_dropped += s_cache[i].pending != nullptr ? 1U : 0U;
      prv_free(&s_cache[i]);
    }
  }
}

int pbl_net__arp_output(struct pbl_net__if *nif, struct pbl_net__buf *b,
                        const struct pbl_net_ipv4_addr *next_hop) {
  struct pbl_net__arp_entry *e;

  if (pbl_net__ipv4_is_broadcast(nif, next_hop)) {
    return pbl_net__eth_output(nif, b, s_broadcast, PBL_NET__ETHERTYPE_IPV4);
  }

  e = prv_find(next_hop);
  if (e != nullptr && e->state == STATE_REACHABLE) {
    return pbl_net__eth_output(nif, b, e->mac, PBL_NET__ETHERTYPE_IPV4);
  }

  if (e == nullptr) {
    e = prv_alloc();
    if (e == nullptr) {
      nif->stats.tx_dropped++;
      pbl_net__buf_free(b);
      return -ENOBUFS;
    }
    e->state = STATE_INCOMPLETE;
    e->ip = *next_hop;
    e->requests = 1U;
    e->time_ms = pbl_net__now_ms();
    (void)prv_send(nif, ARP_OP_REQUEST, &nif->ipv4_addr, s_zero_mac, next_hop, s_broadcast);
  }

  // One packet waits per address, the newest, and only so many in all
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

void pbl_net__arp_tick(struct pbl_net__if *nif) {
  uint64_t now = pbl_net__now_ms();

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_cache); i++) {
    struct pbl_net__arp_entry *e = &s_cache[i];

    if (e->state == STATE_REACHABLE && now - e->time_ms >= REACHABLE_MS) {
      prv_free(e);
    } else if (e->state == STATE_INCOMPLETE && now - e->time_ms >= RETRY_MS) {
      if (e->requests >= MAX_REQUESTS) {
        nif->stats.tx_dropped += e->pending != nullptr ? 1U : 0U;
        prv_free(e);
      } else {
        e->requests++;
        e->time_ms = now;
        (void)prv_send(nif, ARP_OP_REQUEST, &nif->ipv4_addr, s_zero_mac, &e->ip, s_broadcast);
      }
    }
  }
}
