/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DECLARE(net, CONFIG_NET_LOG_LEVEL);

// DHCPv4 client (RFC 2131). What a server sends is checked before anything of it is used: the
// transaction and hardware address must be ours, options are walked within the message, and
// those that would spread it over other fields (option overload) make it refused. An address is
// taken only once nobody else answers for it, and announced (RFC 5227).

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
#define OPT_PARAMS    55U
#define OPT_MAX_SIZE  57U
#define OPT_T1        58U
#define OPT_T2        59U
#define OPT_CLIENT_ID 61U
#define OPT_END       255U

#define MSG_DISCOVER 1U
#define MSG_OFFER    2U
#define MSG_REQUEST  3U
#define MSG_DECLINE  4U
#define MSG_ACK      5U
#define MSG_NAK      6U
#define MSG_RELEASE  7U

#define FLAG_BROADCAST 0x8000U

#define BACKOFF_FIRST_S      4U
#define BACKOFF_MAX_S        64U
#define REQUEST_TRIES        4U
#define RENEW_MIN_S          60U
#define PROBES               3U
#define PROBE_WAIT_MS        1000U
#define ANNOUNCE_WAIT_MS     2000U
#define ANNOUNCES            2U
#define ANNOUNCE_INTERVAL_MS 2000U
#define DECLINE_WAIT_MS      10000U
#define NAK_WAIT_MS          4000U
// Without a lease by then, a link-local address is taken meanwhile (RFC 3927 1.9)
#define LINK_LOCAL_WAIT_MS 5000U

enum state {
  STATE_OFF,
  STATE_SELECTING,
  STATE_REQUESTING,
  STATE_PROBING,
  STATE_BOUND,
  STATE_RENEWING,
  STATE_REBINDING,
};

// What a message from a server says, checked
struct offer {
  uint8_t type;
  struct pbl_net_ipv4_addr yiaddr;
  struct pbl_net_ipv4_addr server;
  struct pbl_net_ipv4_addr mask;
  struct pbl_net_ipv4_addr router;
  struct pbl_net_sockaddr dns[2];
  uint8_t num_dns;
  uint32_t lease_s;
  uint32_t t1_s;
  uint32_t t2_s;
  bool has_server;
  bool has_mask;
  bool has_router;
};

static struct {
  uint8_t state;
  uint32_t xid;
  uint8_t tries;
  uint32_t backoff_s;
  uint64_t started_ms;
  // The next send, probe or step: 0 for none
  uint64_t next_ms;
  struct offer lease;
  uint8_t probes;
  uint8_t announces;
  uint64_t announce_ms;
  // When the last request went: the lease runs from then (RFC 2131 4.4.1)
  uint64_t requested_ms;
  uint64_t t1_ms;
  uint64_t t2_ms;
  uint64_t expire_ms;
  // When link-local starts while no lease comes, 0 once it did
  uint64_t link_local_ms;
  bool conflict;
} s_dhcp;

static uint64_t prv_now(void) {
  return pbl_net__now_ms();
}

void pbl_net__dhcp_reset(void) {
  memset(&s_dhcp, 0, sizeof(s_dhcp));
}

bool pbl_net__dhcp_running(void) {
  return s_dhcp.state != STATE_OFF;
}

/* Addresses */

static bool prv_zero(const struct pbl_net_ipv4_addr *a) {
  return (a->b[0] | a->b[1] | a->b[2] | a->b[3]) == 0U;
}

static bool prv_eq(const struct pbl_net_ipv4_addr *a, const struct pbl_net_ipv4_addr *b) {
  return memcmp(a->b, b->b, sizeof(a->b)) == 0;
}

static bool prv_unicast(const struct pbl_net_ipv4_addr *a) {
  return a->b[0] != 0U && a->b[0] != 127U && a->b[0] < 224U;
}

// Contiguous, between /1 and /30
static bool prv_valid_mask(const struct pbl_net_ipv4_addr *m) {
  uint32_t v = pbl_get_be32(m->b);
  uint32_t inv = ~v;

  return v != 0U && (inv & (inv + 1U)) == 0U && (inv >= 3U);
}

static struct pbl_net_ipv4_addr prv_classful_mask(const struct pbl_net_ipv4_addr *a) {
  if (a->b[0] < 128U) {
    return (struct pbl_net_ipv4_addr){{255, 0, 0, 0}};
  }
  if (a->b[0] < 192U) {
    return (struct pbl_net_ipv4_addr){{255, 255, 0, 0}};
  }

  return (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
}

// Neither the network nor the broadcast address of its prefix
static bool prv_host_of(const struct pbl_net_ipv4_addr *a, const struct pbl_net_ipv4_addr *m) {
  uint32_t v = pbl_get_be32(a->b);
  uint32_t mask = pbl_get_be32(m->b);

  return prv_unicast(a) && (v & ~mask) != 0U && (v & ~mask) != ~mask;
}

static bool prv_same_net(const struct pbl_net_ipv4_addr *a, const struct pbl_net_ipv4_addr *b,
                         const struct pbl_net_ipv4_addr *m) {
  return (pbl_get_be32(a->b) & pbl_get_be32(m->b)) == (pbl_get_be32(b->b) & pbl_get_be32(m->b));
}

/* Messages */

static uint8_t *prv_opt(uint8_t *p, uint8_t code, const void *data, uint8_t len) {
  p[0] = code;
  p[1] = len;
  memcpy(&p[2], data, len);

  return &p[2U + len];
}

static void prv_send(struct pbl_net__if *nif, uint8_t type) {
  static const uint8_t params[] = {OPT_MASK,      OPT_ROUTER, OPT_DNS, OPT_LEASE,
                                   OPT_SERVER_ID, OPT_T1,     OPT_T2};
  bool bound =
      s_dhcp.state == STATE_RENEWING || s_dhcp.state == STATE_REBINDING || (type == MSG_RELEASE);
  struct pbl_net_ipv4_addr src = bound ? nif->ipv4_addr : (struct pbl_net_ipv4_addr){0};
  struct pbl_net_ipv4_addr dst = type == MSG_RELEASE || s_dhcp.state == STATE_RENEWING
                                     ? s_dhcp.lease.server
                                     : (struct pbl_net_ipv4_addr){{0xFF, 0xFF, 0xFF, 0xFF}};
  uint8_t client_id[1U + PBL_NET__MAC_LEN] = {HTYPE_ETH};
  uint32_t secs = (uint32_t)((prv_now() - s_dhcp.started_ms) / 1000U);
  struct pbl_net__buf *b;
  uint8_t *p, *m, *o;
  uint16_t cksum;

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, PBL_NET__UDP_HDR_LEN + SEND_LEN);
  memset(p, 0, PBL_NET__UDP_HDR_LEN + SEND_LEN);
  m = &p[PBL_NET__UDP_HDR_LEN];

  m[0] = OP_REQUEST;
  m[1] = HTYPE_ETH;
  m[2] = PBL_NET__MAC_LEN;
  pbl_put_be32(s_dhcp.xid, &m[4]);
  pbl_put_be16((uint16_t)PBL_MIN(secs, 0xFFFFU), &m[8]);
  // Replies broadcast while we have no address to take them at
  pbl_put_be16(bound ? 0U : FLAG_BROADCAST, &m[10]);
  if (bound) {
    memcpy(&m[12], nif->ipv4_addr.b, 4U);
  }
  memcpy(&m[28], nif->mac, PBL_NET__MAC_LEN);
  pbl_put_be32(MAGIC, &m[FIXED_LEN]);

  memcpy(&client_id[1], nif->mac, PBL_NET__MAC_LEN);
  o = &m[MIN_LEN];
  o = prv_opt(o, OPT_MSG_TYPE, &type, 1U);
  o = prv_opt(o, OPT_CLIENT_ID, client_id, sizeof(client_id));
  if (type == MSG_DISCOVER || type == MSG_REQUEST) {
    uint8_t max_size[2];

    pbl_put_be16((uint16_t)(nif->mtu - PBL_NET__IPV4_HDR_LEN - PBL_NET__UDP_HDR_LEN), max_size);
    o = prv_opt(o, OPT_MAX_SIZE, max_size, sizeof(max_size));
    o = prv_opt(o, OPT_PARAMS, params, sizeof(params));
  }
  if ((type == MSG_REQUEST && s_dhcp.state == STATE_REQUESTING) || type == MSG_DECLINE) {
    o = prv_opt(o, OPT_REQUESTED, s_dhcp.lease.yiaddr.b, 4U);
  }
  if ((type == MSG_REQUEST && s_dhcp.state == STATE_REQUESTING) || type == MSG_DECLINE ||
      type == MSG_RELEASE) {
    o = prv_opt(o, OPT_SERVER_ID, s_dhcp.lease.server.b, 4U);
  }
  *o = OPT_END;

  pbl_put_be16(PORT_CLIENT, &p[0]);
  pbl_put_be16(PORT_SERVER, &p[2]);
  pbl_put_be16(PBL_NET__UDP_HDR_LEN + SEND_LEN, &p[4]);
  cksum =
      pbl_net__ipv4_cksum(&src, &dst, PBL_NET__IP_PROTO_UDP, p, PBL_NET__UDP_HDR_LEN + SEND_LEN);
  // A computed zero is sent as all ones: zero means none
  pbl_put_be16(cksum != 0U ? cksum : 0xFFFFU, &p[6]);

  if (bound) {
    (void)pbl_net__ipv4_output(nif, b, PBL_NET__IP_PROTO_UDP, &dst);
  } else {
    (void)pbl_net__ipv4_output_unconfigured(nif, b, PBL_NET__IP_PROTO_UDP);
  }
}

// Options of a message, walked within it: false for one malformed or to be refused
static bool prv_parse_options(const uint8_t *p, size_t len, struct offer *o) {
  size_t i = 0U;
  bool seen[256] = {false};

  while (i < len) {
    uint8_t code = p[i++];
    uint8_t olen;
    const uint8_t *v;

    if (code == OPT_PAD) {
      continue;
    }
    if (code == OPT_END) {
      return true;
    }
    if (i >= len) {
      return false;
    }
    olen = p[i++];
    if (olen > len - i) {
      return false;
    }
    v = &p[i];
    i += olen;

    // The first of an option counts; a message spread over its other fields is not taken
    if (code == OPT_OVERLOAD) {
      return false;
    }
    if (seen[code]) {
      continue;
    }
    seen[code] = true;

    switch (code) {
      case OPT_MSG_TYPE:
        if (olen == 1U) {
          o->type = v[0];
        }
        break;
      case OPT_SERVER_ID:
        if (olen == 4U) {
          memcpy(o->server.b, v, 4U);
          o->has_server = true;
        }
        break;
      case OPT_MASK:
        if (olen == 4U) {
          memcpy(o->mask.b, v, 4U);
          o->has_mask = true;
        }
        break;
      case OPT_ROUTER:
        if (olen >= 4U && olen % 4U == 0U) {
          memcpy(o->router.b, v, 4U);
          o->has_router = true;
        }
        break;
      case OPT_DNS:
        for (size_t j = 0U; olen % 4U == 0U && j + 4U <= olen && o->num_dns < 2U; j += 4U) {
          struct pbl_net_sockaddr *d = &o->dns[o->num_dns];

          *d = (struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 53U};
          memcpy(d->ipv4.b, &v[j], 4U);
          if (prv_unicast(&d->ipv4) && memcmp(d->ipv4.b, "\xFF\xFF\xFF\xFF", 4U) != 0) {
            o->num_dns++;
          }
        }
        break;
      case OPT_LEASE:
        if (olen == 4U) {
          o->lease_s = pbl_get_be32(v);
        }
        break;
      case OPT_T1:
        if (olen == 4U) {
          o->t1_s = pbl_get_be32(v);
        }
        break;
      case OPT_T2:
        if (olen == 4U) {
          o->t2_s = pbl_get_be32(v);
        }
        break;
      default:
        break;
    }
  }

  // No end option: the options ran to the end of the message
  return true;
}

// A message for us, its values checked against each other: false for anything to ignore
static bool prv_parse(struct pbl_net__if *nif, const uint8_t *data, size_t len, struct offer *o) {
  struct pbl_net__rd rd = pbl_net__rd(data, len);
  uint8_t op = pbl_net__rd_u8(&rd);
  uint8_t htype = pbl_net__rd_u8(&rd);
  uint8_t hlen = pbl_net__rd_u8(&rd);
  uint32_t xid;
  const uint8_t *chaddr;

  (void)pbl_net__rd_u8(&rd);
  xid = pbl_net__rd_be32(&rd);
  // secs, flags, ciaddr
  (void)pbl_net__rd_skip(&rd, 8U);
  const uint8_t *yiaddr = pbl_net__rd_bytes(&rd, 4U);
  // siaddr, giaddr
  (void)pbl_net__rd_skip(&rd, 8U);
  chaddr = pbl_net__rd_bytes(&rd, 16U);
  (void)pbl_net__rd_skip(&rd, 192U);

  *o = (struct offer){0};

  if (!pbl_net__rd_ok(&rd) || len < MIN_LEN || op != OP_REPLY || htype != HTYPE_ETH ||
      hlen != PBL_NET__MAC_LEN || xid != s_dhcp.xid ||
      memcmp(chaddr, nif->mac, PBL_NET__MAC_LEN) != 0 || pbl_get_be32(&data[FIXED_LEN]) != MAGIC ||
      !prv_parse_options(&data[MIN_LEN], len - MIN_LEN, o) || !o->has_server ||
      !prv_unicast(&o->server)) {
    return false;
  }

  memcpy(o->yiaddr.b, yiaddr, 4U);

  if (o->type == MSG_NAK) {
    return true;
  }

  if (o->type != MSG_OFFER && o->type != MSG_ACK) {
    return false;
  }

  if (!o->has_mask) {
    o->mask = prv_classful_mask(&o->yiaddr);
  }
  if (!prv_valid_mask(&o->mask) || !prv_host_of(&o->yiaddr, &o->mask)) {
    return false;
  }

  // A router off the network, or the address itself, is left out
  if (o->has_router &&
      (!prv_host_of(&o->router, &o->mask) || !prv_same_net(&o->router, &o->yiaddr, &o->mask) ||
       prv_eq(&o->router, &o->yiaddr))) {
    o->has_router = false;
  }

  if (o->lease_s == 0U) {
    return false;
  }
  if (o->lease_s != UINT32_MAX &&
      (o->t1_s == 0U || o->t2_s == 0U || o->t1_s >= o->t2_s || o->t2_s >= o->lease_s)) {
    o->t1_s = o->lease_s / 2U;
    o->t2_s = (uint32_t)((uint64_t)o->lease_s * 7U / 8U);
  }

  return true;
}

/* States */

static void prv_new_xid(void) {
  uint32_t r = 0U;

  (void)pbl_net__random_u32(&r);
  s_dhcp.xid = r;
}

// A delay of @p s seconds, give or take one (RFC 2131 4.1)
static uint64_t prv_jitter_ms(uint32_t s) {
  uint32_t r = 0U;

  (void)pbl_net__random_u32(&r);

  return (uint64_t)s * 1000U - 1000U + r % 2001U;
}

static void prv_drop_address(struct pbl_net__if *nif) {
  if (s_dhcp.state >= STATE_BOUND && nif->ipv4_set) {
    nif->ipv4_set = false;
    memset(&nif->ipv4_addr, 0, sizeof(nif->ipv4_addr));
    memset(&nif->ipv4_mask, 0, sizeof(nif->ipv4_mask));
    memset(&nif->ipv4_gw, 0, sizeof(nif->ipv4_gw));
    pbl_net__dns_set_servers(nif, PBL_NET__DNS_DHCP, nullptr, 0U, 0U);
  }
}

static void prv_discover(struct pbl_net__if *nif, uint64_t delay_ms) {
  prv_drop_address(nif);
  prv_new_xid();
  s_dhcp.state = STATE_SELECTING;
  s_dhcp.tries = 0U;
  s_dhcp.backoff_s = BACKOFF_FIRST_S;
  s_dhcp.started_ms = prv_now();
  s_dhcp.next_ms = prv_now() + delay_ms;
  s_dhcp.link_local_ms = prv_now() + LINK_LOCAL_WAIT_MS;
}

static void prv_bind(struct pbl_net__if *nif) {
  const struct offer *l = &s_dhcp.lease;
  uint64_t from = s_dhcp.requested_ms;

  // The lease replaces a link-local address taken while waiting
  pbl_net__ipv4ll_stop(nif);
  s_dhcp.link_local_ms = 0U;

  nif->ipv4_addr = l->yiaddr;
  nif->ipv4_mask = l->mask;
  nif->ipv4_gw = l->has_router ? l->router : (struct pbl_net_ipv4_addr){0};
  nif->ipv4_set = true;
  pbl_net__dns_set_servers(nif, PBL_NET__DNS_DHCP, l->dns, l->num_dns, l->lease_s);

  s_dhcp.state = STATE_BOUND;
  if (l->lease_s == UINT32_MAX) {
    s_dhcp.t1_ms = s_dhcp.t2_ms = s_dhcp.expire_ms = UINT64_MAX;
  } else {
    s_dhcp.t1_ms = from + (uint64_t)l->t1_s * 1000U;
    s_dhcp.t2_ms = from + (uint64_t)l->t2_s * 1000U;
    s_dhcp.expire_ms = from + (uint64_t)l->lease_s * 1000U;
  }
  s_dhcp.next_ms = s_dhcp.t1_ms;

  PBL_LOG_DBG("DHCP bound, lease %lu s", (unsigned long)l->lease_s);
}

// Tells the others the address is ours now, so that they forget who had it before
static void prv_announce(struct pbl_net__if *nif) {
  uint64_t now = prv_now();

  (void)pbl_net__arp_request(nif, &s_dhcp.lease.yiaddr, &s_dhcp.lease.yiaddr);
  s_dhcp.announces++;
  s_dhcp.announce_ms = now + ANNOUNCE_INTERVAL_MS;
  s_dhcp.next_ms =
      s_dhcp.announces < ANNOUNCES ? PBL_MIN(s_dhcp.announce_ms, s_dhcp.t1_ms) : s_dhcp.t1_ms;
}

static void prv_send_request(struct pbl_net__if *nif) {
  uint64_t now = prv_now();

  prv_send(nif, MSG_REQUEST);
  s_dhcp.requested_ms = now;

  if (s_dhcp.state == STATE_REQUESTING) {
    s_dhcp.next_ms = now + prv_jitter_ms(s_dhcp.backoff_s);
    s_dhcp.backoff_s = PBL_MIN(s_dhcp.backoff_s * 2U, BACKOFF_MAX_S);
  } else {
    // Half the time left, no less than a minute (RFC 2131 4.4.5)
    uint64_t until = s_dhcp.state == STATE_RENEWING ? s_dhcp.t2_ms : s_dhcp.expire_ms;
    uint64_t half = until > now ? (until - now) / 2U : 0U;

    s_dhcp.next_ms = now + PBL_MAX(half, (uint64_t)RENEW_MIN_S * 1000U);
    if (s_dhcp.next_ms > until) {
      s_dhcp.next_ms = until;
    }
  }
}

void pbl_net__dhcp_input(struct pbl_net__if *nif, const uint8_t *data, size_t len) {
  struct offer o;

  if (s_dhcp.state == STATE_OFF || s_dhcp.state == STATE_PROBING || s_dhcp.state == STATE_BOUND ||
      !prv_parse(nif, data, len, &o)) {
    return;
  }

  switch (s_dhcp.state) {
    case STATE_SELECTING:
      if (o.type == MSG_OFFER) {
        s_dhcp.lease = o;
        s_dhcp.state = STATE_REQUESTING;
        s_dhcp.tries = 0U;
        s_dhcp.backoff_s = BACKOFF_FIRST_S;
        prv_send_request(nif);
      }
      break;

    case STATE_REQUESTING:
      // Only the server whose offer we took, for the address it offered
      if (!prv_eq(&o.server, &s_dhcp.lease.server)) {
        break;
      }
      if (o.type == MSG_NAK) {
        prv_discover(nif, NAK_WAIT_MS);
      } else if (o.type == MSG_ACK && prv_eq(&o.yiaddr, &s_dhcp.lease.yiaddr)) {
        s_dhcp.lease = o;
        s_dhcp.state = STATE_PROBING;
        s_dhcp.probes = 0U;
        s_dhcp.announces = 0U;
        s_dhcp.conflict = false;
        s_dhcp.next_ms = prv_now();
      }
      break;

    case STATE_RENEWING:
    case STATE_REBINDING:
      // Rebinding asks every server, and any may answer
      if (o.type == MSG_NAK &&
          (s_dhcp.state == STATE_REBINDING || prv_eq(&o.server, &s_dhcp.lease.server))) {
        prv_discover(nif, NAK_WAIT_MS);
      } else if (o.type == MSG_ACK && prv_eq(&o.yiaddr, &nif->ipv4_addr) &&
                 (s_dhcp.state == STATE_REBINDING || prv_eq(&o.server, &s_dhcp.lease.server))) {
        s_dhcp.lease = o;
        prv_bind(nif);
      }
      break;

    default:
      break;
  }
}

void pbl_net__dhcp_arp(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *spa,
                       const struct pbl_net_ipv4_addr *tpa, bool request) {
  const struct pbl_net_ipv4_addr *probed = &s_dhcp.lease.yiaddr;

  // Someone has it, or probes for it too
  if (s_dhcp.state == STATE_PROBING &&
      (prv_eq(spa, probed) || (request && prv_zero(spa) && prv_eq(tpa, probed)))) {
    if (!s_dhcp.conflict) {
      nif->stats.arp_conflicts++;
    }
    s_dhcp.conflict = true;
  }
}

void pbl_net__dhcp_tick(struct pbl_net__if *nif) {
  uint64_t now = prv_now();

  if (s_dhcp.state == STATE_OFF || !nif->link_up) {
    return;
  }

  if (s_dhcp.state < STATE_BOUND && s_dhcp.link_local_ms != 0U && now >= s_dhcp.link_local_ms) {
    s_dhcp.link_local_ms = 0U;
    pbl_net__ipv4ll_start(nif);
  }

  if (s_dhcp.state >= STATE_BOUND && now >= s_dhcp.expire_ms) {
    PBL_LOG_WRN("DHCP lease expired");
    prv_discover(nif, 0U);
    return;
  }

  if (s_dhcp.state == STATE_PROBING && s_dhcp.conflict) {
    PBL_LOG_WRN("DHCP address in use");
    prv_send(nif, MSG_DECLINE);
    prv_discover(nif, DECLINE_WAIT_MS);
    return;
  }

  if (s_dhcp.next_ms == 0U || now < s_dhcp.next_ms) {
    return;
  }

  switch (s_dhcp.state) {
    case STATE_SELECTING:
      prv_send(nif, MSG_DISCOVER);
      s_dhcp.next_ms = now + prv_jitter_ms(s_dhcp.backoff_s);
      s_dhcp.backoff_s = PBL_MIN(s_dhcp.backoff_s * 2U, BACKOFF_MAX_S);
      break;

    case STATE_REQUESTING:
      if (++s_dhcp.tries > REQUEST_TRIES) {
        prv_discover(nif, 0U);
      } else {
        prv_send_request(nif);
      }
      break;

    case STATE_PROBING:
      if (s_dhcp.probes < PROBES) {
        (void)pbl_net__arp_request(nif, &(struct pbl_net_ipv4_addr){0}, &s_dhcp.lease.yiaddr);
        s_dhcp.probes++;
        s_dhcp.next_ms = now + (s_dhcp.probes < PROBES ? PROBE_WAIT_MS : ANNOUNCE_WAIT_MS);
      } else {
        prv_bind(nif);
        prv_announce(nif);
      }
      break;

    case STATE_BOUND:
      if (s_dhcp.announces < ANNOUNCES && now >= s_dhcp.announce_ms) {
        prv_announce(nif);
      }
      if (now >= s_dhcp.t1_ms) {
        prv_new_xid();
        s_dhcp.started_ms = now;
        s_dhcp.state = STATE_RENEWING;
        prv_send_request(nif);
      }
      break;

    case STATE_RENEWING:
      if (now >= s_dhcp.t2_ms) {
        s_dhcp.state = STATE_REBINDING;
      }
      prv_send_request(nif);
      break;

    case STATE_REBINDING:
      prv_send_request(nif);
      break;

    default:
      break;
  }
}

void pbl_net__dhcp_start(struct pbl_net__if *nif) {
  prv_discover(nif, 0U);
}

void pbl_net__dhcp_stop(struct pbl_net__if *nif) {
  if (s_dhcp.state >= STATE_BOUND) {
    prv_send(nif, MSG_RELEASE);
    prv_drop_address(nif);
  }
  s_dhcp.state = STATE_OFF;
}

void pbl_net__dhcp_link_up(struct pbl_net__if *nif) {
  if (s_dhcp.state != STATE_OFF) {
    prv_discover(nif, 0U);
  }
}
