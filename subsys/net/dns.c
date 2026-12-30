/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/net/dns.h>
#include <pbl/net/socket.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

// A DNS stub resolver (RFC 1035, RFC 3596): A and AAAA queries over UDP to the servers the
// interface has. A response counts only if it answers the query: from the server's address and
// port, to a random source port, with the random ID and the very question asked. Names in it are
// read with compression pointers that only point back, a few at most, within the lengths names
// and labels may have.

#define DNS_PORT 53U
#define HDR_LEN  12U

#define FLAG_QR     0x8000U
#define FLAG_OPCODE 0x7800U
#define FLAG_TC     0x0200U
#define FLAG_RD     0x0100U
#define RCODE_MASK  0x000FU

#define RCODE_OK       0U
#define RCODE_NXDOMAIN 3U

#define CLASS_IN   1U
#define TYPE_CNAME 5U

#define LABEL_MAX    63U
#define POINTERS_MAX 16U
#define CNAMES_MAX   8U

#define TTL_MAX_S   3600U
#define ATTEMPT_MS  2000U
#define ATTEMPTS    2U
#define CACHE_ADDRS 4U

struct cache_entry {
  uint8_t name[PBL_NET__DNS_NAME_MAX];
  uint8_t name_len;
  uint8_t family;
  uint8_t num;
  struct pbl_net_sockaddr addrs[CACHE_ADDRS];
  uint64_t until_ms;
};

static struct cache_entry s_cache[CONFIG_NET_DNS_CACHE];
// The servers set, of no interface, asked before those the interfaces learnt
static struct pbl_net_sockaddr s_static[CONFIG_NET_DNS_SERVERS];
static size_t s_num_static;

void pbl_net__dns_reset(void) {
  memset(s_cache, 0, sizeof(s_cache));
  s_num_static = 0U;
}

/* Servers */

void pbl_net__dns_set_servers(struct pbl_net__if *nif, uint8_t source,
                              const struct pbl_net_sockaddr *addrs, size_t n, uint32_t lifetime_s) {
  uint64_t until =
      lifetime_s == UINT32_MAX ? UINT64_MAX : pbl_net__now_ms() + (uint64_t)lifetime_s * 1000U;
  struct pbl_net__dns_server kept[CONFIG_NET_DNS_SERVERS];
  size_t k = 0U;

  if (source == PBL_NET__DNS_STATIC) {
    s_num_static = PBL_MIN(n, PBL_ARRAY_SIZE(s_static));
    for (size_t i = 0U; i < s_num_static; i++) {
      s_static[i] = addrs[i];
      s_static[i].port = DNS_PORT;
    }
    return;
  }

  // Kept in order of source, the new ones in place of the old of theirs
  for (uint8_t src = PBL_NET__DNS_DHCP; src <= PBL_NET__DNS_RDNSS; src++) {
    if (src == source) {
      for (size_t i = 0U; i < n && k < PBL_ARRAY_SIZE(kept); i++) {
        kept[k] =
            (struct pbl_net__dns_server){.addr = addrs[i], .source = source, .until_ms = until};
        kept[k++].addr.port = DNS_PORT;
      }
      continue;
    }
    for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->dns) && k < PBL_ARRAY_SIZE(kept); i++) {
      if (nif->dns[i].source == src) {
        kept[k++] = nif->dns[i];
      }
    }
  }

  memset(nif->dns, 0, sizeof(nif->dns));
  memcpy(nif->dns, kept, k * sizeof(kept[0]));
}

void pbl_net__dns_update_rdnss(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *addr,
                               uint32_t lifetime_s) {
  uint64_t now = pbl_net__now_ms();
  size_t k = 0U;

  // Those of routers come last: one refreshed goes to the end, so that they keep the order they
  // are advertised in
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->dns); i++) {
    const struct pbl_net__dns_server s = nif->dns[i];

    if (s.source != PBL_NET__DNS_NONE && s.until_ms > now &&
        !(s.source == PBL_NET__DNS_RDNSS && pbl_net__ipv6_eq(&s.addr.ipv6, addr))) {
      nif->dns[k++] = s;
    }
  }
  memset(&nif->dns[k], 0, (PBL_ARRAY_SIZE(nif->dns) - k) * sizeof(nif->dns[0]));

  if (lifetime_s == 0U || k == PBL_ARRAY_SIZE(nif->dns)) {
    return;
  }

  nif->dns[k] = (struct pbl_net__dns_server){
    .addr = {.family = PBL_NET_IPV6, .port = DNS_PORT, .ipv6 = *addr},
    .source = PBL_NET__DNS_RDNSS,
    .until_ms = lifetime_s == UINT32_MAX ? UINT64_MAX : now + (uint64_t)lifetime_s * 1000U,
  };
  // A link-local address says nothing of its link
  if (pbl_net__ipv6_is_link_local(addr)) {
    nif->dns[k].addr.scope = nif->index;
  }
}

/* Names */

int pbl_net__dns_encode_name(const char *name, uint8_t out[PBL_NET__DNS_NAME_MAX]) {
  size_t n = 0U;
  size_t pos = 0U;
  size_t label = 0U;

  while (n < PBL_NET__DNS_NAME_MAX && name[n] != '\0') {
    n++;
  }

  // A final dot names the root, and changes nothing
  if (n != 0U && name[n - 1U] == '.') {
    n--;
  }
  if (n == 0U || n + 2U > PBL_NET__DNS_NAME_MAX) {
    return -EINVAL;
  }

  for (size_t i = 0U; i <= n; i++) {
    if (i == n || name[i] == '.') {
      size_t len = i - label;

      if (len == 0U || len > LABEL_MAX) {
        return -EINVAL;
      }
      out[pos++] = (uint8_t)len;
      for (size_t j = label; j < i; j++) {
        char c = name[j];

        out[pos++] = (uint8_t)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
      }
      label = i + 1U;
    } else if (name[i] == '\0') {
      return -EINVAL;
    }
  }
  out[pos++] = 0U;

  return (int)pos;
}

bool pbl_net__dns_read_name(const uint8_t *msg, size_t len, size_t *off, uint8_t *out,
                            size_t *out_len) {
  size_t pos = *off;
  size_t n = 0U;
  uint32_t jumps = 0U;
  bool jumped = false;

  for (;;) {
    uint8_t l;

    if (pos >= len) {
      return false;
    }
    l = msg[pos];

    if ((l & 0xC0U) == 0xC0U) {
      size_t target;

      if (pos + 1U >= len || ++jumps > POINTERS_MAX) {
        return false;
      }
      target = ((size_t)(l & 0x3FU) << 8) | msg[pos + 1U];
      if (target >= pos) {
        return false;
      }
      if (!jumped) {
        *off = pos + 2U;
        jumped = true;
      }
      pos = target;
      continue;
    }

    if ((l & 0xC0U) != 0U || l > LABEL_MAX || pos + 1U + l > len ||
        n + 1U + l + (l != 0U ? 1U : 0U) > PBL_NET__DNS_NAME_MAX) {
      return false;
    }

    out[n++] = l;
    if (l == 0U) {
      break;
    }
    for (size_t i = 0U; i < l; i++) {
      uint8_t c = msg[pos + 1U + i];

      out[n++] = c >= 'A' && c <= 'Z' ? (uint8_t)(c - 'A' + 'a') : c;
    }
    pos += 1U + l;
  }

  if (!jumped) {
    *off = pos + 1U;
  }
  *out_len = n;

  return true;
}

static bool prv_name_eq(const uint8_t *a, size_t a_len, const uint8_t *b, size_t b_len) {
  return a_len == b_len && memcmp(a, b, a_len) == 0;
}

/* Responses */

int pbl_net__dns_parse(const uint8_t *msg, size_t len, uint16_t id, const uint8_t *qname,
                       size_t qname_len, uint16_t qtype, struct pbl_net_sockaddr *addrs, size_t max,
                       uint32_t *ttl_s) {
  uint8_t name[PBL_NET__DNS_NAME_MAX];
  uint8_t target[PBL_NET__DNS_NAME_MAX];
  size_t name_len, target_len = qname_len;
  size_t off = HDR_LEN;
  uint16_t flags, qdcount, ancount;
  uint32_t cnames = 0U;
  uint32_t ttl = TTL_MAX_S;
  size_t found = 0U;

  if (len < HDR_LEN || pbl_get_be16(msg) != id) {
    return -EBADMSG;
  }

  flags = pbl_get_be16(&msg[2]);
  qdcount = pbl_get_be16(&msg[4]);
  ancount = pbl_get_be16(&msg[6]);

  // An answer to a standard query, whole, to our one question
  if ((flags & FLAG_QR) == 0U || (flags & FLAG_OPCODE) != 0U || (flags & FLAG_TC) != 0U ||
      qdcount != 1U) {
    return -EBADMSG;
  }

  if (!pbl_net__dns_read_name(msg, len, &off, name, &name_len) || off + 4U > len ||
      !prv_name_eq(name, name_len, qname, qname_len) || pbl_get_be16(&msg[off]) != qtype ||
      pbl_get_be16(&msg[off + 2U]) != CLASS_IN) {
    return -EBADMSG;
  }
  off += 4U;

  if ((flags & RCODE_MASK) == RCODE_NXDOMAIN) {
    return -ENOENT;
  }
  if ((flags & RCODE_MASK) != RCODE_OK) {
    return -EAGAIN;
  }

  memcpy(target, qname, qname_len);

  // Records of the name asked, or of the names it is an alias of, in order
  for (uint16_t i = 0U; i < ancount; i++) {
    uint16_t type, class, rdlen;
    uint32_t rttl;

    if (!pbl_net__dns_read_name(msg, len, &off, name, &name_len) || off + 10U > len) {
      return -EBADMSG;
    }
    type = pbl_get_be16(&msg[off]);
    class = pbl_get_be16(&msg[off + 2U]);
    rttl = pbl_get_be32(&msg[off + 4U]);
    // With the top bit set, it is read as 0 (RFC 2181 8)
    if (rttl > INT32_MAX) {
      rttl = 0U;
    }
    rdlen = pbl_get_be16(&msg[off + 8U]);
    off += 10U;
    if (rdlen > len - off) {
      return -EBADMSG;
    }

    if (class == CLASS_IN && prv_name_eq(name, name_len, target, target_len)) {
      if (type == TYPE_CNAME) {
        size_t r = off;

        if (++cnames > CNAMES_MAX ||
            !pbl_net__dns_read_name(msg, off + rdlen, &r, target, &target_len) ||
            r != off + rdlen) {
          return -EBADMSG;
        }
        ttl = PBL_MIN(ttl, rttl);
      } else if (type == qtype &&
                 rdlen == (qtype == PBL_NET__DNS_TYPE_A ? 4U : PBL_NET__IPV6_ADDR_LEN)) {
        if (found < max) {
          struct pbl_net_sockaddr *a = &addrs[found++];

          *a = (struct pbl_net_sockaddr){
            .family = qtype == PBL_NET__DNS_TYPE_A ? PBL_NET_IPV4 : PBL_NET_IPV6
          };
          memcpy(qtype == PBL_NET__DNS_TYPE_A ? a->ipv4.b : a->ipv6.b, &msg[off], rdlen);
        }
        ttl = PBL_MIN(ttl, rttl);
      }
    }

    off += rdlen;
  }

  if (found == 0U) {
    return -ENOENT;
  }

  *ttl_s = ttl;

  return (int)found;
}

/* Cache */

static struct cache_entry *prv_cache_find(const uint8_t *name, size_t len, uint8_t family) {
  uint64_t now = pbl_net__now_ms();

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_cache); i++) {
    struct cache_entry *e = &s_cache[i];

    if (e->num != 0U && e->until_ms > now && e->family == family &&
        prv_name_eq(e->name, e->name_len, name, len)) {
      return e;
    }
  }

  return nullptr;
}

static void prv_cache_add(const uint8_t *name, size_t len, uint8_t family,
                          const struct pbl_net_sockaddr *addrs, size_t n, uint32_t ttl_s) {
  struct cache_entry *e = nullptr;

  if (PBL_ARRAY_SIZE(s_cache) == 0U || ttl_s == 0U) {
    return;
  }

  // The entry closest to expiring goes
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_cache); i++) {
    if (e == nullptr || s_cache[i].until_ms < e->until_ms) {
      e = &s_cache[i];
    }
  }

  memcpy(e->name, name, len);
  e->name_len = (uint8_t)len;
  e->family = family;
  e->num = (uint8_t)PBL_MIN(n, PBL_ARRAY_SIZE(e->addrs));
  memcpy(e->addrs, addrs, e->num * sizeof(addrs[0]));
  e->until_ms = pbl_net__now_ms() + (uint64_t)PBL_MIN(ttl_s, TTL_MAX_S) * 1000U;
}

/* The API */

int pbl_net_set_dns(const struct pbl_net_sockaddr *servers, size_t n) {
  for (size_t i = 0U; i < n; i++) {
    if (servers[i].family != PBL_NET_IPV4 && servers[i].family != PBL_NET_IPV6) {
      return -EINVAL;
    }
  }

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  pbl_net__dns_set_servers(nullptr, PBL_NET__DNS_STATIC, servers, n, UINT32_MAX);
  pbl_net__unlock();

  return 0;
}

size_t pbl_net_get_dns(struct pbl_net_sockaddr *servers, size_t max) {
  uint64_t now = pbl_net__now_ms();
  size_t n = 0U;

  if (!pbl_net__lock()) {
    return 0U;
  }

  for (size_t i = 0U; i < s_num_static && n < max; i++) {
    servers[n++] = s_static[i];
  }

  PBL_NET__IF_FOREACH(nif) {
    for (size_t i = 0U; i < PBL_ARRAY_SIZE(nif->dns) && n < max; i++) {
      if (nif->dns[i].source != PBL_NET__DNS_NONE && nif->dns[i].until_ms > now) {
        servers[n++] = nif->dns[i].addr;
      }
    }
  }

  pbl_net__unlock();

  return n;
}

// One query to one server: the number of addresses, or a negative errno
static int prv_query(const struct pbl_net_sockaddr *server, const uint8_t *qname, size_t qname_len,
                     uint16_t qtype, struct pbl_net_sockaddr *addrs, size_t max, uint32_t *ttl_s,
                     pbl_timeout_t timeout) {
  uint64_t deadline = pbl_uptime_ticks() + timeout.ticks;
  uint8_t msg[512];
  uint32_t r;
  uint16_t id;
  int s, ret, len;

  ret = pbl_net__random_u32(&r);
  if (ret != 0) {
    return ret;
  }
  id = (uint16_t)r;

  memset(msg, 0, HDR_LEN);
  pbl_put_be16(id, &msg[0]);
  pbl_put_be16(FLAG_RD, &msg[2]);
  pbl_put_be16(1U, &msg[4]);
  memcpy(&msg[HDR_LEN], qname, qname_len);
  pbl_put_be16(qtype, &msg[HDR_LEN + qname_len]);
  pbl_put_be16(CLASS_IN, &msg[HDR_LEN + qname_len + 2U]);

  s = pbl_net_socket((enum pbl_net_family)server->family, PBL_NET_DGRAM);
  if (s < 0) {
    return s;
  }

  // Connected from a random port: datagrams from elsewhere never reach it
  ret = pbl_net_connect(s, server, PBL_NO_WAIT);
  if (ret == 0) {
    ret = pbl_net_send(s, msg, HDR_LEN + qname_len + 4U, PBL_NO_WAIT);
  }

  while (ret >= 0) {
    uint64_t now = pbl_uptime_ticks();

    len = pbl_net_recv(s, msg, sizeof(msg),
                       now < deadline ? PBL_TICKS((pbl_tick_t)(deadline - now)) : PBL_NO_WAIT);
    if (len < 0) {
      ret = len == -EAGAIN ? -ETIMEDOUT : len;
      break;
    }
    ret = pbl_net__dns_parse(msg, (size_t)len, id, qname, qname_len, qtype, addrs, max, ttl_s);
    // Anything that is not the answer is dropped, and the answer waited for
    if (ret != -EBADMSG) {
      break;
    }
    ret = 0;
  }

  (void)pbl_net_close(s);

  return ret;
}

int pbl_net_resolve(const char *name, enum pbl_net_family family, struct pbl_net_sockaddr *addrs,
                    size_t max, pbl_timeout_t timeout) {
  struct pbl_net_sockaddr servers[CONFIG_NET_DNS_SERVERS];
  uint8_t qname[PBL_NET__DNS_NAME_MAX];
  uint16_t qtype = family == PBL_NET_IPV4 ? PBL_NET__DNS_TYPE_A : PBL_NET__DNS_TYPE_AAAA;
  uint64_t deadline = pbl_uptime_ticks() + timeout.ticks;
  struct cache_entry *e;
  size_t num_servers;
  int qname_len, ret = -ETIMEDOUT;

  if ((family != PBL_NET_IPV4 && family != PBL_NET_IPV6) || max == 0U) {
    return -EINVAL;
  }

  qname_len = pbl_net__dns_encode_name(name, qname);
  if (qname_len < 0) {
    return qname_len;
  }

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }
  e = prv_cache_find(qname, (size_t)qname_len, (uint8_t)family);
  if (e != nullptr) {
    size_t n = PBL_MIN((size_t)e->num, max);

    memcpy(addrs, e->addrs, n * sizeof(addrs[0]));
    pbl_net__unlock();
    return (int)n;
  }
  pbl_net__unlock();

  num_servers = pbl_net_get_dns(servers, PBL_ARRAY_SIZE(servers));
  if (num_servers == 0U) {
    return -ENETUNREACH;
  }

  for (uint32_t attempt = 0U; attempt < ATTEMPTS; attempt++) {
    for (size_t i = 0U; i < num_servers; i++) {
      pbl_timeout_t wait = PBL_MSEC(ATTEMPT_MS);
      uint32_t ttl_s = 0U;

      if (!pbl_timeout_is_forever(timeout)) {
        uint64_t now = pbl_uptime_ticks();

        if (now >= deadline) {
          return -ETIMEDOUT;
        }
        if (deadline - now < wait.ticks) {
          wait = PBL_TICKS((pbl_tick_t)(deadline - now));
        }
      }

      ret = prv_query(&servers[i], qname, (size_t)qname_len, qtype, addrs, max, &ttl_s, wait);
      if (ret > 0) {
        if (pbl_net__lock()) {
          prv_cache_add(qname, (size_t)qname_len, (uint8_t)family, addrs, (size_t)ret, ttl_s);
          pbl_net__unlock();
        }
        return ret;
      }
      // The name does not exist, whichever server says so
      if (ret == -ENOENT) {
        return ret;
      }
    }
  }

  return ret;
}
