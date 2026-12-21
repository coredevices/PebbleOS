/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/net/mdns.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

// Multicast DNS responder (RFC 6762) for the host name and DNS-SD services (RFC 6763). Names are
// probed three times, 250 ms apart, then announced twice, a second apart. A response naming them
// while probing is a conflict: the name is changed and probed again. One with other data for a
// unique record later has the name probed again as it is, to be given up only if that probe is
// lost (RFC 6762 9). Of simultaneous probes, the one whose records sort lower defers a second
// (RFC 6762 8.2). Nothing runs once announced, until the link or an address changes. Queries are
// answered at once: with a unicast response if asked or from a port other than 5353 (legacy), else
// multicast to the group they came on, each record at most once a second but to probes. Known
// answers are not repeated. Messages are not compressed.

static_assert(CONFIG_NET_MCAST_GROUPS >= 2, "mDNS joins two groups");

#define HDR_LEN 12U

#define FLAG_QR     0x8000U
#define FLAG_AA     0x0400U
#define FLAG_OPCODE 0x7800U
#define RCODE_MASK  0x000FU

#define CLASS_IN  1U
#define CLASS_ANY 255U
// Cache flush in a record, unicast response in a question
#define CLASS_TOP 0x8000U
#define TYPE_A    1U
#define TYPE_PTR  12U
#define TYPE_TXT  16U
#define TYPE_AAAA 28U
#define TYPE_SRV  33U
#define TYPE_NSEC 47U
#define TYPE_ANY  255U

#define TTL_HOST_S   120U
#define TTL_OTHER_S  4500U
#define TTL_LEGACY_S 10U
#define IP_TTL       255U

#define PROBES      3U
#define PROBE_MS    250U
#define ANNOUNCES   2U
#define ANNOUNCE_MS 1000U
#define DEFER_MS    1000U
#define RATE_MS     1000U

#define LABEL_MAX     63U
#define TXT_MAX       400U
#define QUESTIONS_MAX 8U
// Records of a name in another probe that are compared with ours
#define TIEBREAK_MAX 8U
#define RDATA_MAX    (PBL_NET__DNS_NAME_MAX + TXT_MAX)
#define MSG_MAX      (PBL_NET__MTU - PBL_NET__IPV6_HDR_LEN - PBL_NET__UDP_HDR_LEN)
#define RECORDS_MAX  (1U + CONFIG_NET_IPV6_ADDRS + 4U * CONFIG_NET_MDNS_SERVICES)

enum state {
  STATE_PROBING,
  STATE_ANNOUNCING,
  STATE_ANNOUNCED,
};

enum kind {
  KIND_A,
  KIND_AAAA,
  KIND_NSEC,
  KIND_PTR,
  KIND_SRV,
  KIND_TXT,
  KIND_SD_PTR,
};

// Rate limited together: the host's records, or one of a service's
enum slot {
  SLOT_PTR,
  SLOT_SRV,
  SLOT_TXT,
  SLOT_SD_PTR,
  SLOT_NUM,
};

struct rec {
  uint8_t kind;
  // Of the IPv6 address for AAAA, of the service for the others
  uint8_t idx;
};

struct svc {
  const struct pbl_net_mdns_service *svc;
  char inst[LABEL_MAX + 1U];
  uint16_t renames;
  // Under its present name
  bool announced;
  uint64_t sent_ms[SLOT_NUM];
};

struct addrs {
  bool has_ipv4;
  struct pbl_net_ipv4_addr ipv4;
  uint8_t n_ipv6;
  struct pbl_net_ipv6_addr ipv6[CONFIG_NET_IPV6_ADDRS];
};

static struct {
  bool running;
  // The interface it runs on
  uint8_t ifindex;
  bool link_up;
  char base[LABEL_MAX + 1U];
  char host[LABEL_MAX + 1U];
  uint16_t renames;
  // The host's records, under its present name
  bool announced;
  uint8_t state;
  uint8_t count;
  uint64_t next_ms;
  uint64_t host_sent_ms;
  struct addrs addrs;
  struct svc svcs[CONFIG_NET_MDNS_SERVICES];
  int groups[2];
} s_mdns;

static const struct pbl_net_sockaddr s_group4 = {
  .family = PBL_NET_IPV4,
  .port = PBL_NET__MDNS_PORT,
  .ipv4 = {{224, 0, 0, 251}},
};
static const struct pbl_net_sockaddr s_group6 = {
  .family = PBL_NET_IPV6,
  .port = PBL_NET__MDNS_PORT,
  .ipv6 = {{0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFB}},
};

// Scratch for names and record data, the lock held
static uint8_t s_msg[MSG_MAX];
static uint8_t s_name[PBL_NET__DNS_NAME_MAX];
static uint8_t s_ours[RDATA_MAX];
static uint8_t s_theirs[RDATA_MAX];

void pbl_net__mdns_reset(void) {
  memset(&s_mdns, 0, sizeof(s_mdns));
}

bool pbl_net__mdns_on(const struct pbl_net__if *nif) {
  return s_mdns.running && s_mdns.ifindex == nif->index;
}

/* Names */

static char prv_lower(char c) {
  return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static size_t prv_put_label(uint8_t *out, size_t n, const char *l, size_t len, bool lower) {
  out[n++] = (uint8_t)len;
  for (size_t i = 0U; i < len; i++) {
    out[n++] = (uint8_t)(lower ? prv_lower(l[i]) : l[i]);
  }
  return n;
}

// The labels of @p s, split at dots
static size_t prv_put_dotted(uint8_t *out, size_t n, const char *s, bool lower) {
  const char *dot;

  while ((dot = strchr(s, '.')) != nullptr) {
    n = prv_put_label(out, n, s, (size_t)(dot - s), lower);
    s = dot + 1;
  }

  return prv_put_label(out, n, s, strlen(s), lower);
}

static size_t prv_put_local(uint8_t *out, size_t n) {
  n = prv_put_label(out, n, "local", 5U, false);
  out[n++] = 0U;
  return n;
}

static size_t prv_host_name(uint8_t *out, bool lower) {
  return prv_put_local(out, prv_put_label(out, 0U, s_mdns.host, strlen(s_mdns.host), lower));
}

static size_t prv_type_name(const struct svc *v, uint8_t *out, bool lower) {
  return prv_put_local(out, prv_put_dotted(out, 0U, v->svc->type, lower));
}

static size_t prv_inst_name(const struct svc *v, uint8_t *out, bool lower) {
  size_t n = prv_put_label(out, 0U, v->inst, strlen(v->inst), lower);

  return prv_put_local(out, prv_put_dotted(out, n, v->svc->type, lower));
}

static size_t prv_sd_name(uint8_t *out) {
  return prv_put_local(out, prv_put_dotted(out, 0U, "_services._dns-sd._udp", false));
}

/* Records */

static uint16_t prv_type(uint8_t kind) {
  static const uint16_t types[] = {
    [KIND_A] = TYPE_A,     [KIND_AAAA] = TYPE_AAAA, [KIND_NSEC] = TYPE_NSEC,  [KIND_PTR] = TYPE_PTR,
    [KIND_SRV] = TYPE_SRV, [KIND_TXT] = TYPE_TXT,   [KIND_SD_PTR] = TYPE_PTR,
  };

  return types[kind];
}

// Only this responder has them: the others are shared
static bool prv_unique(uint8_t kind) {
  return kind != KIND_PTR && kind != KIND_SD_PTR;
}

static uint32_t prv_ttl(uint8_t kind) {
  return kind <= KIND_NSEC || kind == KIND_SRV ? TTL_HOST_S : TTL_OTHER_S;
}

static bool prv_is_host(uint8_t kind) {
  return kind <= KIND_NSEC;
}

static size_t prv_owner(const struct rec *r, uint8_t *out, bool lower) {
  const struct svc *v = &s_mdns.svcs[r->idx];

  switch (r->kind) {
    case KIND_PTR:
      return prv_type_name(v, out, lower);
    case KIND_SRV:
    case KIND_TXT:
      return prv_inst_name(v, out, lower);
    case KIND_SD_PTR:
      return prv_sd_name(out);
    default:
      return prv_host_name(out, lower);
  }
}

static size_t prv_rdata(const struct rec *r, uint8_t *out, bool lower) {
  const struct svc *v = &s_mdns.svcs[r->idx];
  size_t n = 0U;

  switch (r->kind) {
    case KIND_A:
      memcpy(out, s_mdns.addrs.ipv4.b, 4U);
      return 4U;
    case KIND_AAAA:
      memcpy(out, s_mdns.addrs.ipv6[r->idx].b, 16U);
      return 16U;
    case KIND_NSEC:
      // The types the host has, in the first window
      n = prv_host_name(out, lower);
      out[n++] = 0U;
      out[n++] = s_mdns.addrs.n_ipv6 > 0U ? 4U : 1U;
      out[n++] = s_mdns.addrs.has_ipv4 ? 0x40U : 0U;
      if (s_mdns.addrs.n_ipv6 > 0U) {
        out[n++] = 0U;
        out[n++] = 0U;
        out[n++] = 0x08U;
      }
      return n;
    case KIND_PTR:
      return prv_inst_name(v, out, lower);
    case KIND_SRV:
      memset(out, 0, 4U);
      pbl_put_be16(v->svc->port, &out[4]);
      return 6U + prv_put_local(
                      &out[6], prv_put_label(&out[6], 0U, s_mdns.host, strlen(s_mdns.host), lower));
    case KIND_TXT:
      for (size_t i = 0U; i < v->svc->n_txt; i++) {
        n = prv_put_label(out, n, v->svc->txt[i], strlen(v->svc->txt[i]), false);
      }
      if (n == 0U) {
        out[n++] = 0U;
      }
      return n;
    default:
      return prv_type_name(v, out, lower);
  }
}

// All our records but NSEC, the host's first
static size_t prv_records(struct rec *out) {
  size_t n = 0U;

  if (s_mdns.addrs.has_ipv4) {
    out[n++] = (struct rec){KIND_A, 0U};
  }
  for (uint8_t i = 0U; i < s_mdns.addrs.n_ipv6; i++) {
    out[n++] = (struct rec){KIND_AAAA, i};
  }
  for (uint8_t i = 0U; i < CONFIG_NET_MDNS_SERVICES; i++) {
    if (s_mdns.svcs[i].svc != nullptr) {
      out[n++] = (struct rec){KIND_PTR, i};
      out[n++] = (struct rec){KIND_SRV, i};
      out[n++] = (struct rec){KIND_TXT, i};
      out[n++] = (struct rec){KIND_SD_PTR, i};
    }
  }

  return n;
}

static uint64_t *prv_sent(const struct rec *r) {
  static const uint8_t slots[] = {
    [KIND_PTR] = SLOT_PTR,
    [KIND_SRV] = SLOT_SRV,
    [KIND_TXT] = SLOT_TXT,
    [KIND_SD_PTR] = SLOT_SD_PTR,
  };

  return prv_is_host(r->kind) ? &s_mdns.host_sent_ms : &s_mdns.svcs[r->idx].sent_ms[slots[r->kind]];
}

/* Messages */

struct msg {
  size_t len;
  size_t cap;
  uint16_t counts[4];
};

static void prv_msg_init(struct msg *m, struct pbl_net__if *nif, uint16_t id, uint16_t flags) {
  // Sent over both families, IPv6 having a size of its own while it is up
  uint16_t mtu =
      pbl_net__ipv6_link_local(nif) != nullptr ? PBL_MIN(nif->mtu, nif->ipv6_mtu) : nif->mtu;
  size_t cap = (size_t)mtu - PBL_NET__IPV6_HDR_LEN - PBL_NET__UDP_HDR_LEN;

  *m = (struct msg){.len = HDR_LEN, .cap = cap < MSG_MAX ? cap : MSG_MAX};
  memset(s_msg, 0, HDR_LEN);
  pbl_put_be16(id, &s_msg[0]);
  pbl_put_be16(flags, &s_msg[2]);
}

static bool prv_put_question(struct msg *m, const uint8_t *name, size_t name_len, uint16_t type,
                             uint16_t cls) {
  if (m->len + name_len + 4U > m->cap) {
    return false;
  }

  memcpy(&s_msg[m->len], name, name_len);
  pbl_put_be16(type, &s_msg[m->len + name_len]);
  pbl_put_be16(cls, &s_msg[m->len + name_len + 2U]);
  m->len += name_len + 4U;
  m->counts[0]++;

  return true;
}

// A record in section @p sect, unless it does not fit
static bool prv_put_rec(struct msg *m, size_t sect, const struct rec *r, uint32_t ttl, bool flush) {
  size_t name_len = prv_owner(r, s_name, false);
  size_t rd_len = prv_rdata(r, s_ours, false);
  uint8_t *p = &s_msg[m->len];

  if (m->len + name_len + 10U + rd_len > m->cap) {
    return false;
  }

  memcpy(p, s_name, name_len);
  p += name_len;
  pbl_put_be16(prv_type(r->kind), &p[0]);
  pbl_put_be16(CLASS_IN | (flush && prv_unique(r->kind) ? CLASS_TOP : 0U), &p[2]);
  pbl_put_be32(ttl, &p[4]);
  pbl_put_be16((uint16_t)rd_len, &p[8]);
  memcpy(&p[10], s_ours, rd_len);
  m->len += name_len + 10U + rd_len;
  m->counts[sect]++;

  return true;
}

static void prv_msg_send(struct pbl_net__if *nif, struct msg *m,
                         const struct pbl_net_sockaddr *to) {
  for (size_t i = 0U; i < 4U; i++) {
    pbl_put_be16(m->counts[i], &s_msg[4U + 2U * i]);
  }

  (void)pbl_net__udp_output(
      nif, &(struct pbl_net_sockaddr){.family = to->family, .port = PBL_NET__MDNS_PORT}, to, s_msg,
      m->len, IP_TTL);
}

// To both groups, as far as there are addresses to send from
static void prv_msg_send_groups(struct pbl_net__if *nif, struct msg *m) {
  if (nif->ipv4_set) {
    prv_msg_send(nif, m, &s_group4);
  }
  if (pbl_net__ipv6_link_local(nif) != nullptr) {
    prv_msg_send(nif, m, &s_group6);
  }
}

static bool prv_can_send(struct pbl_net__if *nif) {
  return nif->link_up && (nif->ipv4_set || pbl_net__ipv6_link_local(nif) != nullptr);
}

// The names probed: the host's, then each service instance's
static void prv_probe(struct pbl_net__if *nif) {
  struct rec recs[RECORDS_MAX];
  size_t n = prv_records(recs);
  struct msg m;
  size_t len;

  prv_msg_init(&m, nif, 0U, 0U);
  len = prv_host_name(s_name, false);
  (void)prv_put_question(&m, s_name, len, TYPE_ANY, CLASS_IN | CLASS_TOP);
  for (size_t i = 0U; i < CONFIG_NET_MDNS_SERVICES; i++) {
    if (s_mdns.svcs[i].svc != nullptr) {
      len = prv_inst_name(&s_mdns.svcs[i], s_name, false);
      (void)prv_put_question(&m, s_name, len, TYPE_ANY, CLASS_IN | CLASS_TOP);
    }
  }
  for (size_t i = 0U; i < n; i++) {
    if (prv_unique(recs[i].kind)) {
      (void)prv_put_rec(&m, 2U, &recs[i], prv_ttl(recs[i].kind), false);
    }
  }

  prv_msg_send_groups(nif, &m);
}

// Whether another service has the type of service @p idx, and so its record in the list of types
static bool prv_type_shared(size_t idx) {
  static uint8_t other[PBL_NET__DNS_NAME_MAX];
  size_t len = prv_type_name(&s_mdns.svcs[idx], s_name, true);

  for (size_t i = 0U; i < CONFIG_NET_MDNS_SERVICES; i++) {
    if (i != idx && s_mdns.svcs[i].svc != nullptr &&
        prv_type_name(&s_mdns.svcs[i], other, true) == len && memcmp(other, s_name, len) == 0) {
      return true;
    }
  }

  return false;
}

// All our records, or those of service @p only, with their TTL or, for goodbyes to those announced,
// none
static void prv_announce(struct pbl_net__if *nif, bool goodbye, int only) {
  struct rec recs[RECORDS_MAX];
  size_t n = prv_records(recs);
  uint64_t now = pbl_net__now_ms();
  struct msg m;

  prv_msg_init(&m, nif, 0U, FLAG_QR | FLAG_AA);
  for (size_t i = 0U; i < n; i++) {
    bool *announced =
        prv_is_host(recs[i].kind) ? &s_mdns.announced : &s_mdns.svcs[recs[i].idx].announced;

    if (only >= 0 && (prv_is_host(recs[i].kind) || recs[i].idx != only ||
                      (recs[i].kind == KIND_SD_PTR && prv_type_shared((size_t)only)))) {
      continue;
    }
    if (goodbye && !*announced) {
      continue;
    }
    *announced = true;
    if (prv_put_rec(&m, 1U, &recs[i], goodbye ? 0U : prv_ttl(recs[i].kind), true)) {
      *prv_sent(&recs[i]) = now;
    }
  }

  if (m.counts[1] != 0U) {
    prv_msg_send_groups(nif, &m);
  }
}

static void prv_restart(uint32_t delay_ms) {
  s_mdns.state = STATE_PROBING;
  s_mdns.count = 0U;
  s_mdns.next_ms = pbl_net__now_ms() + delay_ms;
  pbl_net__mdns_kick();
}

/* Addresses */

static void prv_snapshot(const struct pbl_net__if *nif, struct addrs *a) {
  memset(a, 0, sizeof(*a));
  a->has_ipv4 = nif->ipv4_set;
  if (a->has_ipv4) {
    a->ipv4 = nif->ipv4_addr;
  }
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->ipv6_addrs); i++) {
    const struct pbl_net__ipv6_ifaddr *ifa = &nif->ipv6_addrs[i];

    if (ifa->state == PBL_NET__IPV6_ADDR_PREFERRED || ifa->state == PBL_NET__IPV6_ADDR_DEPRECATED) {
      a->ipv6[a->n_ipv6++] = ifa->addr;
    }
  }
}

uint32_t pbl_net__mdns_tick(void) {
  struct pbl_net__if *nif;
  struct addrs a;
  uint64_t now = pbl_net__now_ms();

  if (!s_mdns.running) {
    return UINT32_MAX;
  }
  nif = pbl_net__if_get(s_mdns.ifindex);

  // A link that came up may be another one: the names are probed again there
  if (nif->link_up != s_mdns.link_up) {
    s_mdns.link_up = nif->link_up;
    if (nif->link_up) {
      prv_restart(0U);
    }
  }

  // Other addresses: announced again
  prv_snapshot(nif, &a);
  if (memcmp(&a, &s_mdns.addrs, sizeof(a)) != 0) {
    s_mdns.addrs = a;
    if (s_mdns.state == STATE_ANNOUNCED) {
      s_mdns.state = STATE_ANNOUNCING;
      s_mdns.count = 0U;
      s_mdns.next_ms = now;
    }
  }

  // Kicked again when the link or an address changes
  if (s_mdns.state == STATE_ANNOUNCED || !prv_can_send(nif)) {
    return UINT32_MAX;
  }

  if (now >= s_mdns.next_ms) {
    if (s_mdns.state == STATE_PROBING) {
      prv_probe(nif);
      s_mdns.next_ms = now + PROBE_MS;
      if (++s_mdns.count == PROBES) {
        s_mdns.state = STATE_ANNOUNCING;
        s_mdns.count = 0U;
      }
    } else {
      prv_announce(nif, false, -1);
      s_mdns.next_ms = now + ANNOUNCE_MS;
      if (++s_mdns.count == ANNOUNCES) {
        s_mdns.state = STATE_ANNOUNCED;
        return UINT32_MAX;
      }
    }
  }

  return (uint32_t)(s_mdns.next_ms - now);
}

/* Input */

struct rr {
  size_t name_len;
  uint16_t type;
  uint16_t cls;
  uint32_t ttl;
  // Of the data in the message
  size_t rd_off;
  uint16_t rd_len;
};

// Reads the record at @p *off into @p rr, its name into s_name
static bool prv_read_rr(const uint8_t *msg, size_t len, size_t *off, struct rr *rr) {
  if (!pbl_net__dns_read_name(msg, len, off, s_name, &rr->name_len) || *off + 10U > len) {
    return false;
  }

  rr->type = pbl_get_be16(&msg[*off]);
  rr->cls = pbl_get_be16(&msg[*off + 2U]);
  rr->ttl = pbl_get_be32(&msg[*off + 4U]);
  rr->rd_len = pbl_get_be16(&msg[*off + 8U]);
  rr->rd_off = *off + 10U;
  if (rr->rd_off + rr->rd_len > len) {
    return false;
  }
  *off = rr->rd_off + rr->rd_len;

  return true;
}

// The data of @p rr with its names expanded and lowercase, into @p out of RDATA_MAX, as ours
// compare
static bool prv_canon(const uint8_t *msg, size_t len, const struct rr *rr, uint8_t *out,
                      size_t *out_len) {
  size_t end = rr->rd_off + rr->rd_len;
  size_t off = rr->rd_off;
  size_t head = rr->type == TYPE_SRV ? 6U : 0U;
  size_t n = 0U;

  if (rr->type != TYPE_PTR && rr->type != TYPE_SRV && rr->type != TYPE_NSEC) {
    if (rr->rd_len > RDATA_MAX) {
      return false;
    }
    memcpy(out, &msg[off], rr->rd_len);
    *out_len = rr->rd_len;
    return true;
  }

  if (head > rr->rd_len) {
    return false;
  }
  memcpy(out, &msg[off], head);
  off += head;
  if (!pbl_net__dns_read_name(msg, end, &off, &out[head], &n)) {
    return false;
  }
  n += head;
  if (end - off > RDATA_MAX - n) {
    return false;
  }
  memcpy(&out[n], &msg[off], end - off);
  *out_len = n + (end - off);

  return true;
}

static bool prv_same_data(const struct rec *r, size_t theirs_len) {
  size_t ours_len = prv_rdata(r, s_ours, true);

  return ours_len == theirs_len && memcmp(s_ours, s_theirs, ours_len) == 0;
}

// Whether s_name, of @p len, is the owner of @p r
static bool prv_owns(const struct rec *r, size_t len) {
  static uint8_t owner[PBL_NET__DNS_NAME_MAX];

  return prv_owner(r, owner, true) == len && memcmp(owner, s_name, len) == 0;
}

// Of our unique names: the host's (-1), a service instance's, or none (-2)
static int prv_unique_name(size_t len) {
  for (size_t i = 0U; i < CONFIG_NET_MDNS_SERVICES; i++) {
    if (s_mdns.svcs[i].svc != nullptr && prv_owns(&(struct rec){KIND_SRV, (uint8_t)i}, len)) {
      return (int)i;
    }
  }

  return prv_owns(&(struct rec){KIND_A, 0U}, len) ? -1 : -2;
}

static void prv_rename(int which) {
  if (which < 0) {
    s_mdns.renames++;
    s_mdns.announced = false;
    (void)snprintf(s_mdns.host, sizeof(s_mdns.host), "%.*s-%u", (int)(LABEL_MAX - 6U), s_mdns.base,
                   (unsigned int)s_mdns.renames + 1U);
  } else {
    struct svc *v = &s_mdns.svcs[which];

    v->renames++;
    v->announced = false;
    (void)snprintf(v->inst, sizeof(v->inst), "%.*s (%u)", (int)(LABEL_MAX - 8U), v->svc->instance,
                   (unsigned int)v->renames + 1U);
  }
}

// A response from another responder: a conflict if it names ours while probing, or has other data
// for one of our unique records. A name is only given up while probing it.
static void prv_response(const uint8_t *msg, size_t len, size_t off, size_t n_rr) {
  struct rec recs[RECORDS_MAX];
  size_t n = prv_records(recs);
  struct rr rr;

  for (size_t i = 0U; i < n_rr; i++) {
    size_t theirs_len;
    int which;
    bool conflict;

    if (!prv_read_rr(msg, len, &off, &rr)) {
      return;
    }
    which = prv_unique_name(rr.name_len);
    if (which == -2 || (rr.cls & ~CLASS_TOP) != CLASS_IN) {
      continue;
    }

    conflict = s_mdns.state == STATE_PROBING;
    if (!conflict && prv_canon(msg, len, &rr, s_theirs, &theirs_len)) {
      bool same_type = false;
      bool same = false;

      for (size_t j = 0U; j < n; j++) {
        if (prv_unique(recs[j].kind) && prv_type(recs[j].kind) == rr.type &&
            prv_owns(&recs[j], rr.name_len)) {
          same_type = true;
          same = same || prv_same_data(&recs[j], theirs_len);
        }
      }
      conflict = same_type && !same;
    }

    if (conflict) {
      if (s_mdns.state == STATE_PROBING) {
        prv_rename(which);
      }
      prv_restart(0U);
      return;
    }
  }
}

// What probes are compared by: class, type, then data
struct key {
  uint16_t cls;
  uint16_t type;
  const uint8_t *data;
  size_t len;
};

static int prv_key_cmp(const struct key *a, const struct key *b) {
  int cmp;

  if (a->cls != b->cls) {
    return a->cls < b->cls ? -1 : 1;
  }
  if (a->type != b->type) {
    return a->type < b->type ? -1 : 1;
  }
  cmp = memcmp(a->data, b->data, a->len < b->len ? a->len : b->len);
  if (cmp != 0 || a->len == b->len) {
    return cmp;
  }

  return a->len < b->len ? -1 : 1;
}

static struct key prv_our_key(const struct rec *r, uint8_t *buf) {
  return (struct key){CLASS_IN, prv_type(r->kind), buf, prv_rdata(r, buf, true)};
}

static bool prv_their_key(const uint8_t *msg, size_t len, const struct rr *rr, uint8_t *buf,
                          struct key *k) {
  size_t n;

  if (!prv_canon(msg, len, rr, buf, &n)) {
    return false;
  }
  *k = (struct key){rr->cls & ~CLASS_TOP, rr->type, buf, n};

  return true;
}

// Of simultaneous probes for a name, the one whose records sort lower defers: both sets sorted,
// then compared pair by pair up to the first difference, a set that ends first being lower
static void prv_tiebreak(const uint8_t *msg, size_t len, size_t off, size_t n_rr) {
  struct rec all[RECORDS_MAX];
  size_t n_all = prv_records(all);

  // The host's name, then each service instance's
  for (int which = -1; which < (int)CONFIG_NET_MDNS_SERVICES; which++) {
    struct rec ours[RECORDS_MAX];
    struct rr theirs[TIEBREAK_MAX];
    size_t n_ours = 0U;
    size_t n_theirs = 0U;
    size_t rr_off = off;
    struct key a, b;
    struct rr rr;
    int cmp = 0;

    for (size_t i = 0U; i < n_rr; i++) {
      if (!prv_read_rr(msg, len, &rr_off, &rr)) {
        return;
      }
      if (n_theirs < TIEBREAK_MAX && prv_unique_name(rr.name_len) == which &&
          prv_their_key(msg, len, &rr, s_theirs, &a)) {
        theirs[n_theirs++] = rr;
      }
    }
    if (n_theirs == 0U) {
      continue;
    }

    for (size_t i = 0U; i < n_all; i++) {
      if (prv_unique(all[i].kind) && (prv_is_host(all[i].kind) ? -1 : (int)all[i].idx) == which) {
        ours[n_ours++] = all[i];
      }
    }

    for (size_t i = 1U; i < n_ours; i++) {
      for (size_t j = i; j > 0U; j--) {
        struct rec tmp = ours[j];

        a = prv_our_key(&ours[j - 1U], s_ours);
        b = prv_our_key(&ours[j], s_theirs);
        if (prv_key_cmp(&a, &b) <= 0) {
          break;
        }
        ours[j] = ours[j - 1U];
        ours[j - 1U] = tmp;
      }
    }
    for (size_t i = 1U; i < n_theirs; i++) {
      for (size_t j = i; j > 0U; j--) {
        struct rr tmp = theirs[j];

        (void)prv_their_key(msg, len, &theirs[j - 1U], s_ours, &a);
        (void)prv_their_key(msg, len, &theirs[j], s_theirs, &b);
        if (prv_key_cmp(&a, &b) <= 0) {
          break;
        }
        theirs[j] = theirs[j - 1U];
        theirs[j - 1U] = tmp;
      }
    }

    for (size_t i = 0U; cmp == 0 && (i < n_ours || i < n_theirs); i++) {
      if (i == n_ours) {
        cmp = -1;
      } else if (i == n_theirs) {
        cmp = 1;
      } else {
        a = prv_our_key(&ours[i], s_ours);
        (void)prv_their_key(msg, len, &theirs[i], s_theirs, &b);
        cmp = prv_key_cmp(&a, &b);
      }
    }

    if (cmp < 0) {
      prv_restart(DEFER_MS);
      return;
    }
  }
}

struct question {
  uint8_t name[PBL_NET__DNS_NAME_MAX];
  size_t name_len;
  uint16_t type;
  bool unicast;
};

// One more than are kept, where those past the limit are parsed
static struct question s_questions[QUESTIONS_MAX + 1U];

// Records that answer @p q into @p answer, NSEC for the types of the host it does not have
static void prv_match(const struct question *q, const struct rec *recs, size_t n, bool *answer,
                      bool *nsec) {
  bool host = false;
  bool any = false;

  memcpy(s_name, q->name, q->name_len);
  for (size_t i = 0U; i < n; i++) {
    if (prv_owns(&recs[i], q->name_len)) {
      host = host || prv_is_host(recs[i].kind);
      if (q->type == TYPE_ANY || q->type == prv_type(recs[i].kind)) {
        answer[i] = true;
        any = true;
      }
    }
  }

  if (!host) {
    host = prv_owns(&(struct rec){KIND_NSEC, 0U}, q->name_len);
  }
  if (host && !any && q->type != TYPE_ANY) {
    *nsec = true;
  }
}

// Known answers: ours the querier has, with at least half their TTL left, are not sent again
static void prv_known(const uint8_t *msg, size_t len, size_t off, size_t n_rr,
                      const struct rec *recs, size_t n, bool *answer) {
  struct rr rr;

  for (size_t i = 0U; i < n_rr; i++) {
    size_t theirs_len;

    if (!prv_read_rr(msg, len, &off, &rr)) {
      return;
    }
    if (!prv_canon(msg, len, &rr, s_theirs, &theirs_len)) {
      continue;
    }
    for (size_t j = 0U; j < n; j++) {
      if (answer[j] && prv_type(recs[j].kind) == rr.type && rr.ttl >= prv_ttl(recs[j].kind) / 2U &&
          prv_owns(&recs[j], rr.name_len) && prv_same_data(&recs[j], theirs_len)) {
        answer[j] = false;
      }
    }
  }
}

// Skips @p n records from @p *off
static bool prv_skip(const uint8_t *msg, size_t len, size_t *off, size_t n) {
  struct rr rr;

  for (size_t i = 0U; i < n; i++) {
    if (!prv_read_rr(msg, len, off, &rr)) {
      return false;
    }
  }

  return true;
}

static void prv_query(struct pbl_net__if *nif, const struct pbl_net_sockaddr *src,
                      const struct pbl_net_sockaddr *dst, const uint8_t *msg, size_t len,
                      const uint16_t counts[4]) {
  struct rec recs[RECORDS_MAX];
  bool answer[RECORDS_MAX] = {false};
  bool extra[RECORDS_MAX] = {false};
  size_t n = prv_records(recs);
  size_t n_q = 0U;
  size_t off = HDR_LEN;
  size_t an_off, ns_off;
  bool legacy = src->port != PBL_NET__MDNS_PORT;
  bool unicast = legacy;
  bool nsec = false;
  bool any = false;
  uint64_t now = pbl_net__now_ms();
  struct pbl_net_sockaddr to;
  struct msg m;

  for (size_t i = 0U; i < counts[0]; i++) {
    struct question *q = &s_questions[n_q];

    if (!pbl_net__dns_read_name(msg, len, &off, q->name, &q->name_len) || off + 4U > len) {
      return;
    }
    q->type = pbl_get_be16(&msg[off]);
    q->unicast = (pbl_get_be16(&msg[off + 2U]) & CLASS_TOP) != 0U;
    off += 4U;
    if ((pbl_get_be16(&msg[off - 2U]) & ~CLASS_TOP) != CLASS_IN &&
        (pbl_get_be16(&msg[off - 2U]) & ~CLASS_TOP) != CLASS_ANY) {
      continue;
    }
    if (n_q < QUESTIONS_MAX) {
      n_q++;
    }
  }

  an_off = off;
  if (!prv_skip(msg, len, &off, counts[1])) {
    return;
  }
  ns_off = off;

  // Not ours until probed: another prober's are compared to ours
  if (s_mdns.state == STATE_PROBING) {
    if (counts[2] > 0U) {
      prv_tiebreak(msg, len, ns_off, counts[2]);
    }
    return;
  }

  for (size_t i = 0U; i < n_q; i++) {
    prv_match(&s_questions[i], recs, n, answer, &nsec);
    unicast = unicast || s_questions[i].unicast;
  }
  prv_known(msg, len, an_off, counts[1], recs, n, answer);

  // Each record multicast at most once a second, but to defend it from a prober
  if (!unicast && counts[2] == 0U) {
    for (size_t i = 0U; i < n; i++) {
      if (answer[i] && now - *prv_sent(&recs[i]) < RATE_MS && *prv_sent(&recs[i]) != 0U) {
        answer[i] = false;
      }
    }
  }

  // What the querier will ask for next: a service's SRV, TXT and addresses, the host's addresses
  for (size_t i = 0U; i < n; i++) {
    any = any || answer[i];
    for (size_t j = 0U; answer[i] && j < n; j++) {
      bool want = false;

      switch (recs[i].kind) {
        case KIND_PTR:
          want = ((recs[j].kind == KIND_SRV || recs[j].kind == KIND_TXT) &&
                  recs[j].idx == recs[i].idx) ||
                 recs[j].kind == KIND_A || recs[j].kind == KIND_AAAA;
          break;
        case KIND_SRV:
        case KIND_A:
        case KIND_AAAA:
          want = recs[j].kind == KIND_A || recs[j].kind == KIND_AAAA;
          break;
        default:
          break;
      }
      extra[j] = extra[j] || (want && !answer[j]);
    }
  }
  if (!any && !nsec) {
    return;
  }

  prv_msg_init(&m, nif, legacy ? pbl_get_be16(&msg[0]) : 0U, FLAG_QR | FLAG_AA);
  // Legacy queriers match the response to their question
  for (size_t i = 0U; legacy && i < n_q; i++) {
    (void)prv_put_question(&m, s_questions[i].name, s_questions[i].name_len, s_questions[i].type,
                           CLASS_IN);
  }
  for (size_t i = 0U; i < n; i++) {
    uint32_t ttl = prv_ttl(recs[i].kind);

    if (answer[i] &&
        prv_put_rec(&m, 1U, &recs[i], legacy && ttl > TTL_LEGACY_S ? TTL_LEGACY_S : ttl, !legacy) &&
        !unicast) {
      *prv_sent(&recs[i]) = now;
    }
  }
  if (nsec) {
    (void)prv_put_rec(&m, 1U, &(struct rec){KIND_NSEC, 0U}, legacy ? TTL_LEGACY_S : TTL_HOST_S,
                      !legacy);
  }
  for (size_t i = 0U; i < n; i++) {
    uint32_t ttl = prv_ttl(recs[i].kind);

    if (extra[i]) {
      (void)prv_put_rec(&m, 3U, &recs[i], legacy && ttl > TTL_LEGACY_S ? TTL_LEGACY_S : ttl,
                        !legacy);
    }
  }

  if (legacy) {
    to = *src;
  } else if (unicast) {
    to = *src;
    to.port = PBL_NET__MDNS_PORT;
  } else {
    to = dst->family == PBL_NET_IPV4 ? s_group4 : s_group6;
  }
  prv_msg_send(nif, &m, &to);
}

void pbl_net__mdns_input(struct pbl_net__if *nif, const struct pbl_net_sockaddr *src,
                         const struct pbl_net_sockaddr *dst, const uint8_t *msg, size_t len) {
  uint16_t counts[4];
  uint16_t flags;
  size_t off = HDR_LEN;

  if (!s_mdns.running || len < HDR_LEN) {
    return;
  }

  flags = pbl_get_be16(&msg[2]);
  for (size_t i = 0U; i < 4U; i++) {
    counts[i] = pbl_get_be16(&msg[4U + 2U * i]);
  }
  if ((flags & (FLAG_OPCODE | RCODE_MASK)) != 0U) {
    return;
  }

  if ((flags & FLAG_QR) == 0U) {
    prv_query(nif, src, dst, msg, len, counts);
    return;
  }

  // Responses come from the port only, and their questions are skipped
  if (src->port != PBL_NET__MDNS_PORT) {
    return;
  }
  for (size_t i = 0U; i < counts[0]; i++) {
    size_t name_len;

    if (!pbl_net__dns_read_name(msg, len, &off, s_name, &name_len) || off + 4U > len) {
      return;
    }
    off += 4U;
  }
  prv_response(msg, len, off, (size_t)counts[1] + counts[2] + counts[3]);
}

/* API */

static bool prv_valid_host(const char *host) {
  size_t len = strlen(host);

  if (len == 0U || len > LABEL_MAX || host[0] == '-' || host[len - 1U] == '-') {
    return false;
  }
  for (size_t i = 0U; i < len; i++) {
    char c = prv_lower(host[i]);

    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
      return false;
    }
  }

  return true;
}

// Labels starting with an underscore, the last _tcp or _udp, as _http._tcp
static bool prv_valid_svc(const struct pbl_net_mdns_service *svc) {
  size_t inst_len, type_len, txt_len = 0U;
  const char *proto;

  if (svc->instance == nullptr || svc->type == nullptr ||
      (svc->txt == nullptr && svc->n_txt != 0U)) {
    return false;
  }

  inst_len = strlen(svc->instance);
  type_len = strlen(svc->type);
  proto = strrchr(svc->type, '.');
  // With room for the number a rename appends
  if (inst_len == 0U || inst_len > LABEL_MAX || type_len < 7U || svc->type[0] != '_' ||
      proto == nullptr || (strcmp(proto, "._tcp") != 0 && strcmp(proto, "._udp") != 0) ||
      1U + PBL_MIN(inst_len + 8U, LABEL_MAX) + 1U + type_len + 7U > PBL_NET__DNS_NAME_MAX) {
    return false;
  }
  // Each label of the type starts with an underscore
  for (const char *l = svc->type;;) {
    const char *dot = strchr(l, '.');
    size_t n = dot != nullptr ? (size_t)(dot - l) : strlen(l);

    if (n < 2U || n > LABEL_MAX || l[0] != '_') {
      return false;
    }
    if (dot == nullptr) {
      break;
    }
    l = dot + 1;
  }

  for (size_t i = 0U; i < svc->n_txt; i++) {
    size_t l = strlen(svc->txt[i]);

    if (l == 0U || l > 255U) {
      return false;
    }
    txt_len += 1U + l;
  }

  return txt_len <= TXT_MAX;
}

int pbl_net_mdns_start(int ifindex, const char *host) {
  struct pbl_net__if *nif;
  uint32_t r = 0U;
  int ret;

  if (host == nullptr || !prv_valid_host(host)) {
    return -EINVAL;
  }

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  if (s_mdns.running) {
    pbl_net__unlock();
    return -EALREADY;
  }

  nif = ifindex > 0 && ifindex <= UINT8_MAX ? pbl_net__if_get((uint8_t)ifindex) : nullptr;
  if (nif == nullptr || nif->loopback) {
    pbl_net__unlock();
    return -ENODEV;
  }

  ret = pbl_net__mcast_join(nif, &s_group4);
  if (ret >= 0) {
    s_mdns.groups[0] = ret;
    ret = pbl_net__mcast_join(nif, &s_group6);
    if (ret < 0) {
      pbl_net__mcast_leave(nif, s_mdns.groups[0]);
    }
  }
  if (ret < 0) {
    pbl_net__unlock();
    return ret;
  }
  s_mdns.groups[1] = ret;

  (void)strcpy(s_mdns.base, host);
  (void)strcpy(s_mdns.host, host);
  s_mdns.renames = 0U;
  s_mdns.announced = false;
  s_mdns.host_sent_ms = 0U;
  s_mdns.ifindex = nif->index;
  s_mdns.link_up = nif->link_up;
  prv_snapshot(nif, &s_mdns.addrs);
  s_mdns.running = true;

  // The first probe waits up to 250 ms, so that devices powered together do not probe together
  (void)pbl_net__random_u32(&r);
  prv_restart(r % PROBE_MS);

  pbl_net__unlock();

  return 0;
}

int pbl_net_mdns_stop(void) {
  struct pbl_net__if *nif;

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  if (!s_mdns.running) {
    pbl_net__unlock();
    return -EALREADY;
  }
  nif = pbl_net__if_get(s_mdns.ifindex);

  if (nif->link_up) {
    prv_announce(nif, true, -1);
  }
  for (size_t i = 0U; i < CONFIG_NET_MDNS_SERVICES; i++) {
    s_mdns.svcs[i].announced = false;
  }
  pbl_net__mcast_leave(nif, s_mdns.groups[0]);
  pbl_net__mcast_leave(nif, s_mdns.groups[1]);
  s_mdns.running = false;

  pbl_net__unlock();

  return 0;
}

int pbl_net_mdns_add_service(const struct pbl_net_mdns_service *svc) {
  struct svc *slot = nullptr;
  int ret = 0;

  if (svc == nullptr || !prv_valid_svc(svc)) {
    return -EINVAL;
  }

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  for (size_t i = 0U; i < CONFIG_NET_MDNS_SERVICES; i++) {
    if (s_mdns.svcs[i].svc == svc) {
      ret = -EALREADY;
    } else if (s_mdns.svcs[i].svc == nullptr && slot == nullptr) {
      slot = &s_mdns.svcs[i];
    }
  }
  if (ret == 0 && slot == nullptr) {
    ret = -ENOBUFS;
  }

  if (ret == 0) {
    *slot = (struct svc){.svc = svc};
    (void)strcpy(slot->inst, svc->instance);
    // Its name is probed, with the others
    if (s_mdns.running) {
      prv_restart(0U);
    }
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_mdns_remove_service(const struct pbl_net_mdns_service *svc) {
  int ret = -ENOENT;

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  for (size_t i = 0U; i < CONFIG_NET_MDNS_SERVICES; i++) {
    if (svc != nullptr && s_mdns.svcs[i].svc == svc) {
      struct pbl_net__if *nif = pbl_net__if_get(s_mdns.ifindex);

      if (s_mdns.running && nif->link_up) {
        prv_announce(nif, true, (int)i);
      }
      s_mdns.svcs[i] = (struct svc){0};
      ret = 0;
    }
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_mdns_get_host(char *buf, size_t len) {
  int ret = 0;

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  if (!s_mdns.running) {
    ret = -EALREADY;
  } else if (strlen(s_mdns.host) >= len) {
    ret = -ENOSPC;
  } else {
    (void)strcpy(buf, s_mdns.host);
  }

  pbl_net__unlock();

  return ret;
}
