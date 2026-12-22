/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"

#include <errno.h>
#include <string.h>

#include <pbl/logging/logging.h>
#include <pbl/net/dhcp_server.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DECLARE(net, CONFIG_NET_LOG_LEVEL);

// DHCPv4 server (RFC 2131) on one link. Replies go to the link broadcast while the host has no
// address (4.1), relayed requests are not taken, and a lease is tied to the hardware address.

#define PORT_SERVER 67U
#define PORT_CLIENT 68U

#define OP_REQUEST 1U
#define OP_REPLY   2U
#define HTYPE_ETH  1U

#define FIXED_LEN 236U
#define MAGIC     0x63825363U
#define MIN_LEN   (FIXED_LEN + 4U)
// What a BOOTP relay has to carry
#define SEND_LEN 300U

#define OPT_PAD       0U
#define OPT_MASK      1U
#define OPT_ROUTER    3U
#define OPT_DNS       6U
#define OPT_REQUESTED 50U
#define OPT_LEASE     51U
#define OPT_OVERLOAD  52U
#define OPT_MSG_TYPE  53U
#define OPT_SERVER_ID 54U
#define OPT_T1        58U
#define OPT_T2        59U
#define OPT_END       255U

#define MSG_DISCOVER 1U
#define MSG_OFFER    2U
#define MSG_REQUEST  3U
#define MSG_DECLINE  4U
#define MSG_ACK      5U
#define MSG_NAK      6U
#define MSG_RELEASE  7U
#define MSG_INFORM   8U

#define LEASE_DEFAULT_S 3600U
// An address offered is held for the host that long
#define OFFER_HOLD_MS 60000U
// One a host found in use is left aside that long
#define DECLINED_MS 600000U

enum prv_lease_state {
  LEASE_FREE,
  LEASE_OFFERED,
  LEASE_BOUND,
  LEASE_DECLINED,
};

struct prv_lease {
  enum prv_lease_state state;
  uint8_t mac[PBL_NET__MAC_LEN];
  uint64_t expires_ms;
};

struct prv_msg {
  uint8_t type;
  bool has_requested;
  struct pbl_net_ipv4_addr requested;
  bool has_server_id;
  struct pbl_net_ipv4_addr server_id;
};

static struct {
  bool running;
  uint8_t ifindex;
  uint32_t first;
  size_t count;
  uint32_t lease_s;
  bool router;
  bool dns;
  struct prv_lease leases[CONFIG_NET_DHCP_SERVER_LEASES];
} s_server;

void pbl_net__dhcp_server_reset(void) {
  memset(&s_server, 0, sizeof(s_server));
}

bool pbl_net__dhcp_server_on(const struct pbl_net__if *nif) {
  return s_server.running && nif->index == s_server.ifindex;
}

static struct pbl_net_ipv4_addr prv_addr(size_t i) {
  struct pbl_net_ipv4_addr a;

  pbl_put_be32(s_server.first + (uint32_t)i, a.b);

  return a;
}

// The index of an address of the pool, or count for one outside it
static size_t prv_index(const struct pbl_net_ipv4_addr *a) {
  const uint32_t v = pbl_get_be32(a->b);

  return (v >= s_server.first && v - s_server.first < s_server.count) ? v - s_server.first
                                                                      : s_server.count;
}

static bool prv_expired(const struct prv_lease *l, uint64_t now) {
  return l->state == LEASE_FREE || now >= l->expires_ms;
}

static size_t prv_find_mac(const uint8_t mac[PBL_NET__MAC_LEN], uint64_t now) {
  for (size_t i = 0U; i < s_server.count; i++) {
    const struct prv_lease *l = &s_server.leases[i];

    if ((l->state == LEASE_OFFERED || l->state == LEASE_BOUND) && !prv_expired(l, now) &&
        memcmp(l->mac, mac, PBL_NET__MAC_LEN) == 0) {
      return i;
    }
  }

  return s_server.count;
}

// Whether a host may have the address of index i: its own, or nobody's now
static bool prv_available(size_t i, const uint8_t mac[PBL_NET__MAC_LEN], uint64_t now) {
  const struct prv_lease *l = &s_server.leases[i];

  return prv_expired(l, now) ||
         (l->state != LEASE_DECLINED && memcmp(l->mac, mac, PBL_NET__MAC_LEN) == 0);
}

// The address for a host: the one it holds, the one it asks for, the one it last had, then
// one never leased, then the one free the longest
static size_t prv_choose(const uint8_t mac[PBL_NET__MAC_LEN], const struct prv_msg *m,
                         uint64_t now) {
  size_t i = prv_find_mac(mac, now);
  size_t oldest = s_server.count;

  if (i < s_server.count) {
    return i;
  }

  if (m->has_requested) {
    i = prv_index(&m->requested);
    if (i < s_server.count && prv_available(i, mac, now)) {
      return i;
    }
  }

  for (i = 0U; i < s_server.count; i++) {
    const struct prv_lease *l = &s_server.leases[i];

    if (l->state != LEASE_FREE && prv_expired(l, now) &&
        memcmp(l->mac, mac, PBL_NET__MAC_LEN) == 0) {
      return i;
    }
  }

  for (i = 0U; i < s_server.count; i++) {
    const struct prv_lease *l = &s_server.leases[i];

    if (l->state == LEASE_FREE) {
      return i;
    }
    if (prv_expired(l, now) &&
        (oldest == s_server.count || l->expires_ms < s_server.leases[oldest].expires_ms)) {
      oldest = i;
    }
  }

  return oldest;
}

// Options of a request, walked within it: false for one malformed or spread over other fields
static bool prv_parse(const uint8_t *p, size_t len, struct prv_msg *m) {
  size_t i = 0U;

  while (i < len) {
    const uint8_t code = p[i++];
    uint8_t olen;

    if (code == OPT_PAD) {
      continue;
    }
    if (code == OPT_END) {
      return m->type != 0U;
    }
    if (i >= len) {
      return false;
    }
    olen = p[i++];
    if (olen > len - i) {
      return false;
    }

    switch (code) {
      case OPT_OVERLOAD:
        return false;
      case OPT_MSG_TYPE:
        if (olen == 1U && m->type == 0U) {
          m->type = p[i];
        }
        break;
      case OPT_REQUESTED:
        if (olen == 4U && !m->has_requested) {
          memcpy(m->requested.b, &p[i], 4U);
          m->has_requested = true;
        }
        break;
      case OPT_SERVER_ID:
        if (olen == 4U && !m->has_server_id) {
          memcpy(m->server_id.b, &p[i], 4U);
          m->has_server_id = true;
        }
        break;
      default:
        break;
    }
    i += olen;
  }

  return false;
}

static uint8_t *prv_opt(uint8_t *p, uint8_t code, const void *data, uint8_t len) {
  p[0] = code;
  p[1] = len;
  memcpy(&p[2], data, len);

  return &p[2U + len];
}

static uint8_t *prv_opt_u32(uint8_t *p, uint8_t code, uint32_t v) {
  uint8_t b[4];

  pbl_put_be32(v, b);

  return prv_opt(p, code, b, sizeof(b));
}

// A reply to the request req, leasing yiaddr unless null
static void prv_reply(struct pbl_net__if *nif, const uint8_t *req, uint8_t type,
                      const struct pbl_net_ipv4_addr *yiaddr) {
  static const struct pbl_net_ipv4_addr bcast = {{0xFF, 0xFF, 0xFF, 0xFF}};
  struct pbl_net_ipv4_addr ciaddr;
  const struct pbl_net_ipv4_addr *dst = &bcast;
  struct pbl_net__buf *b;
  uint8_t *p;
  uint8_t *m;
  uint8_t *o;
  uint16_t cksum;

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, PBL_NET__UDP_HDR_LEN + SEND_LEN);
  memset(p, 0, PBL_NET__UDP_HDR_LEN + SEND_LEN);
  m = &p[PBL_NET__UDP_HDR_LEN];

  m[0] = OP_REPLY;
  m[1] = HTYPE_ETH;
  m[2] = PBL_NET__MAC_LEN;
  // The transaction, flags, client address and hardware address of the request
  memcpy(&m[4], &req[4], 4U);
  memcpy(&m[10], &req[10], 2U);
  memcpy(ciaddr.b, &req[12], 4U);
  if (type != MSG_NAK) {
    memcpy(&m[12], ciaddr.b, 4U);
  }
  if (yiaddr != nullptr) {
    memcpy(&m[16], yiaddr->b, 4U);
  }
  memcpy(&m[28], &req[28], 16U);
  pbl_put_be32(MAGIC, &m[FIXED_LEN]);

  o = &m[MIN_LEN];
  o = prv_opt(o, OPT_MSG_TYPE, &type, 1U);
  o = prv_opt(o, OPT_SERVER_ID, nif->ipv4_addr.b, 4U);
  if (type != MSG_NAK) {
    if (yiaddr != nullptr) {
      o = prv_opt_u32(o, OPT_LEASE, s_server.lease_s);
      o = prv_opt_u32(o, OPT_T1, s_server.lease_s / 2U);
      o = prv_opt_u32(o, OPT_T2, (uint32_t)((uint64_t)s_server.lease_s * 7U / 8U));
    }
    o = prv_opt(o, OPT_MASK, nif->ipv4_mask.b, 4U);
    if (s_server.router) {
      o = prv_opt(o, OPT_ROUTER, nif->ipv4_addr.b, 4U);
    }
    if (s_server.dns) {
      o = prv_opt(o, OPT_DNS, nif->ipv4_addr.b, 4U);
    }
  }
  *o = OPT_END;

  // A host with an address takes replies there; one without, from the link broadcast
  if (type != MSG_NAK && (ciaddr.b[0] | ciaddr.b[1] | ciaddr.b[2] | ciaddr.b[3]) != 0U) {
    dst = &ciaddr;
  }

  pbl_put_be16(PORT_SERVER, &p[0]);
  pbl_put_be16(PORT_CLIENT, &p[2]);
  pbl_put_be16(PBL_NET__UDP_HDR_LEN + SEND_LEN, &p[4]);
  cksum = pbl_net__ipv4_cksum(&nif->ipv4_addr, dst, PBL_NET__IP_PROTO_UDP, p,
                              PBL_NET__UDP_HDR_LEN + SEND_LEN);
  pbl_put_be16(cksum != 0U ? cksum : 0xFFFFU, &p[6]);

  (void)pbl_net__ipv4_output(nif, b, PBL_NET__IP_PROTO_UDP, &nif->ipv4_addr, dst);
}

static void prv_request(struct pbl_net__if *nif, const uint8_t *req, const struct prv_msg *m,
                        uint64_t now) {
  const uint8_t *mac = &req[28];
  struct pbl_net_ipv4_addr ciaddr;
  struct pbl_net_ipv4_addr want;
  size_t i;

  memcpy(ciaddr.b, &req[12], 4U);

  // Selecting: another server's offer was taken, ours goes
  if (m->has_server_id && memcmp(m->server_id.b, nif->ipv4_addr.b, 4U) != 0) {
    i = prv_find_mac(mac, now);
    if (i < s_server.count && s_server.leases[i].state == LEASE_OFFERED) {
      s_server.leases[i].state = LEASE_FREE;
    }
    return;
  }

  // The address asked for when selecting or rebooting, the one held when renewing
  if (m->has_requested) {
    want = m->requested;
  } else {
    want = ciaddr;
  }

  i = prv_index(&want);
  if (i >= s_server.count || !prv_available(i, mac, now)) {
    // Not ours to answer for, unless it is on our link
    if (m->has_server_id || pbl_net__ipv4_on_link(nif, &want)) {
      prv_reply(nif, req, MSG_NAK, nullptr);
    }
    return;
  }

  // One address a host: the one it had goes
  for (size_t j = 0U; j < s_server.count; j++) {
    struct prv_lease *l = &s_server.leases[j];

    if (j != i && (l->state == LEASE_OFFERED || l->state == LEASE_BOUND) &&
        memcmp(l->mac, mac, PBL_NET__MAC_LEN) == 0) {
      l->state = LEASE_FREE;
    }
  }

  s_server.leases[i].state = LEASE_BOUND;
  memcpy(s_server.leases[i].mac, mac, PBL_NET__MAC_LEN);
  s_server.leases[i].expires_ms = now + (uint64_t)s_server.lease_s * 1000U;
  prv_reply(nif, req, MSG_ACK, &want);
}

void pbl_net__dhcp_server_input(struct pbl_net__if *nif, const uint8_t *data, size_t len) {
  const uint64_t now = pbl_net__now_ms();
  const struct pbl_net_ipv4_addr first = prv_addr(0U);
  struct prv_msg m = {0};
  struct pbl_net_ipv4_addr a;
  size_t i;

  if (!nif->ipv4_set || nif->ipv4_ll || len < MIN_LEN || data[0] != OP_REQUEST ||
      data[1] != HTYPE_ETH || data[2] != PBL_NET__MAC_LEN ||
      pbl_get_be32(&data[FIXED_LEN]) != MAGIC || !prv_parse(&data[MIN_LEN], len - MIN_LEN, &m)) {
    return;
  }

  // The address of the interface may have changed since the start
  if (!pbl_net__ipv4_on_link(nif, &first) || prv_index(&nif->ipv4_addr) < s_server.count) {
    return;
  }

  // Relayed requests are not taken
  if ((data[24] | data[25] | data[26] | data[27]) != 0U) {
    return;
  }

  switch (m.type) {
    case MSG_DISCOVER:
      i = prv_choose(&data[28], &m, now);
      if (i >= s_server.count) {
        PBL_LOG_DBG("dhcp server: no address left");
        return;
      }
      if (s_server.leases[i].state != LEASE_BOUND || prv_expired(&s_server.leases[i], now)) {
        s_server.leases[i].state = LEASE_OFFERED;
        s_server.leases[i].expires_ms = now + OFFER_HOLD_MS;
      }
      memcpy(s_server.leases[i].mac, &data[28], PBL_NET__MAC_LEN);
      a = prv_addr(i);
      prv_reply(nif, data, MSG_OFFER, &a);
      break;
    case MSG_REQUEST:
      prv_request(nif, data, &m, now);
      break;
    case MSG_DECLINE:
      i = m.has_requested ? prv_index(&m.requested) : s_server.count;
      if (i < s_server.count && m.has_server_id &&
          memcmp(m.server_id.b, nif->ipv4_addr.b, 4U) == 0 &&
          memcmp(s_server.leases[i].mac, &data[28], PBL_NET__MAC_LEN) == 0) {
        s_server.leases[i].state = LEASE_DECLINED;
        memset(s_server.leases[i].mac, 0, PBL_NET__MAC_LEN);
        s_server.leases[i].expires_ms = now + DECLINED_MS;
      }
      break;
    case MSG_RELEASE:
      memcpy(a.b, &data[12], 4U);
      i = prv_index(&a);
      // Kept as the host's, for it to have again unless taken meanwhile
      if (i < s_server.count && s_server.leases[i].state == LEASE_BOUND &&
          memcmp(s_server.leases[i].mac, &data[28], PBL_NET__MAC_LEN) == 0) {
        s_server.leases[i].expires_ms = now;
      }
      break;
    case MSG_INFORM:
      prv_reply(nif, data, MSG_ACK, nullptr);
      break;
    default:
      break;
  }
}

int pbl_net_dhcp_server_start(int ifindex, const struct pbl_net_dhcp_server_params *params) {
  struct pbl_net__if *nif;
  uint32_t addr;
  uint32_t mask;
  uint32_t first;
  size_t count;
  int ret = 0;

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  nif = ifindex > 0 && ifindex <= UINT8_MAX ? pbl_net__if_get((uint8_t)ifindex) : nullptr;
  if (s_server.running) {
    ret = -EALREADY;
  } else if (nif == nullptr || nif->loopback || nif->p2p) {
    ret = -ENODEV;
  } else if (!nif->ipv4_set || nif->ipv4_ll) {
    ret = -EADDRNOTAVAIL;
  }
  if (ret != 0) {
    pbl_net__unlock();
    return ret;
  }

  addr = pbl_get_be32(nif->ipv4_addr.b);
  mask = pbl_get_be32(nif->ipv4_mask.b);
  first = pbl_get_be32(params->first.b);
  if (first == 0U) {
    first = addr + 1U;
  }
  count = (params->count != 0U) ? params->count : CONFIG_NET_DHCP_SERVER_LEASES;

  // Hosts of the prefix, without the interface's own address
  if (count > CONFIG_NET_DHCP_SERVER_LEASES || (first & mask) != (addr & mask) ||
      (first & ~mask) == 0U || ((first + (uint32_t)count - 1U) & mask) != (addr & mask) ||
      ((first + (uint32_t)count - 1U) & ~mask) == ~mask ||
      (addr >= first && addr - first < count)) {
    pbl_net__unlock();
    return -EINVAL;
  }

  memset(s_server.leases, 0, sizeof(s_server.leases));
  s_server.ifindex = nif->index;
  s_server.first = first;
  s_server.count = count;
  s_server.lease_s = (params->lease_s != 0U) ? params->lease_s : LEASE_DEFAULT_S;
  s_server.router = params->router;
  s_server.dns = params->dns;
  s_server.running = true;

  pbl_net__unlock();

  return 0;
}

int pbl_net_dhcp_server_stop(void) {
  int ret = 0;

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  if (!s_server.running) {
    ret = -EALREADY;
  }
  s_server.running = false;

  pbl_net__unlock();

  return ret;
}

size_t pbl_net_dhcp_server_get_leases(struct pbl_net_dhcp_lease *leases, size_t max) {
  size_t n = 0U;
  uint64_t now;

  if (!pbl_net__lock()) {
    return 0U;
  }

  now = pbl_net__now_ms();
  for (size_t i = 0U; s_server.running && i < s_server.count; i++) {
    const struct prv_lease *l = &s_server.leases[i];

    if (l->state != LEASE_BOUND || prv_expired(l, now)) {
      continue;
    }
    if (n < max) {
      memcpy(leases[n].mac, l->mac, sizeof(leases[n].mac));
      leases[n].addr = prv_addr(i);
      leases[n].left_s = (uint32_t)((l->expires_ms - now) / 1000U);
    }
    n++;
  }

  pbl_net__unlock();

  return n;
}
