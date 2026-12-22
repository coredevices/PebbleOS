/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

// UDP (RFC 768) and the sockets on it. A datagram is taken only whole, its length that of the IP
// payload and its checksum right; IPv6 ones must have one (RFC 8200).

#define PORT_DHCP_SERVER 67U
#define PORT_DHCP_CLIENT 68U

#define PORT_DYNAMIC_FIRST 49152U
#define PORT_DYNAMIC_COUNT 16384U

static_assert(CONFIG_NET_UDP_RX_BYTES >= sizeof(struct pbl_net__dgram) + PBL_NET__MTU -
                                             PBL_NET__IPV4_HDR_LEN - PBL_NET__UDP_HDR_LEN,
              "socket buffer holds a datagram");

struct pbl_net__sock pbl_net__socks[CONFIG_NET_UDP_SOCKETS];

void pbl_net__udp_reset(void) {
  memset(pbl_net__socks, 0, sizeof(pbl_net__socks));
}

static bool prv_zero(const void *p, size_t len) {
  const uint8_t *b = p;

  for (size_t i = 0U; i < len; i++) {
    if (b[i] != 0U) {
      return false;
    }
  }

  return true;
}

static bool prv_addr_any(const struct pbl_net_sockaddr *a) {
  return a->family == PBL_NET_IPV4 ? prv_zero(a->ipv4.b, sizeof(a->ipv4.b))
                                   : prv_zero(a->ipv6.b, sizeof(a->ipv6.b));
}

static bool prv_addr_eq(const struct pbl_net_sockaddr *a, const struct pbl_net_sockaddr *b) {
  return a->family == PBL_NET_IPV4 ? memcmp(a->ipv4.b, b->ipv4.b, sizeof(a->ipv4.b)) == 0
                                   : pbl_net__ipv6_eq(&a->ipv6, &b->ipv6);
}

static uint16_t prv_cksum(const struct pbl_net_sockaddr *src, const struct pbl_net_sockaddr *dst,
                          const uint8_t *data, size_t len) {
  if (src->family == PBL_NET_IPV6) {
    return pbl_net__ipv6_cksum(&src->ipv6, &dst->ipv6, PBL_NET__IP_PROTO_UDP, data, len);
  }

  return pbl_net__ipv4_cksum(&src->ipv4, &dst->ipv4, PBL_NET__IP_PROTO_UDP, data, len);
}

/* Socket buffers */

static size_t prv_ring_free(const struct pbl_net__sock *sk) {
  return sizeof(sk->ring) - sk->ring_used;
}

static void prv_ring_write(struct pbl_net__sock *sk, const void *data, size_t len) {
  size_t tail = (sk->ring_head + sk->ring_used) % sizeof(sk->ring);
  size_t first = PBL_MIN(len, sizeof(sk->ring) - tail);

  memcpy(&sk->ring[tail], data, first);
  memcpy(sk->ring, (const uint8_t *)data + first, len - first);
  sk->ring_used += len;
}

static void prv_ring_read(struct pbl_net__sock *sk, void *data, size_t len) {
  size_t first = PBL_MIN(len, sizeof(sk->ring) - sk->ring_head);

  if (data != nullptr) {
    memcpy(data, &sk->ring[sk->ring_head], first);
    memcpy((uint8_t *)data + first, sk->ring, len - first);
  }
  sk->ring_head = (sk->ring_head + len) % sizeof(sk->ring);
  sk->ring_used -= len;
}

static void prv_deliver(struct pbl_net__sock *sk, const struct pbl_net_sockaddr *from,
                        const uint8_t *data, size_t len) {
  const struct pbl_net__dgram hdr = {.from = *from, .len = (uint16_t)len};
  bool was_empty = sk->ring_used == 0U;

  if (sizeof(hdr) + len > prv_ring_free(sk)) {
    sk->rx_dropped++;
    return;
  }

  prv_ring_write(sk, &hdr, sizeof(hdr));
  prv_ring_write(sk, data, len);

  if (was_empty || pbl_net__sock_missed(sk->fd)) {
    pbl_net__sock_event(sk->fd);
  }
}

int pbl_net__udp_recv(struct pbl_net__sock *sk, void *buf, size_t len,
                      struct pbl_net_sockaddr *from, bool trunc) {
  struct pbl_net__dgram hdr;
  size_t n;

  if (sk->ring_used == 0U) {
    return -EAGAIN;
  }

  prv_ring_read(sk, &hdr, sizeof(hdr));

  if (hdr.len > len && !trunc) {
    prv_ring_read(sk, nullptr, hdr.len);
    return -EMSGSIZE;
  }

  n = PBL_MIN(hdr.len, len);
  prv_ring_read(sk, buf, n);
  prv_ring_read(sk, nullptr, hdr.len - n);
  if (from != nullptr) {
    *from = hdr.from;
  }

  return (int)n;
}

/* Sockets */

void pbl_net__udp_close(struct pbl_net__sock *sk) {
  PBL_NET__IF_FOREACH(nif) {
    for (size_t i = 0U; i < CONFIG_NET_MCAST_GROUPS; i++) {
      if ((sk->groups[nif->index - 1U] & (1UL << i)) != 0U) {
        pbl_net__mcast_leave(nif, (int)i);
      }
    }
  }
  memset(sk, 0, sizeof(*sk));
}

// The interface a group is joined on: the one its scope names, else the one the socket is kept
// to, else the one packets to the group leave by
static struct pbl_net__if *prv_group_if(const struct pbl_net__sock *sk,
                                        const struct pbl_net_sockaddr *group) {
  struct pbl_net__if *nif = group->scope != 0U  ? pbl_net__if_get(group->scope)
                            : sk->ifindex != 0U ? pbl_net__if_get(sk->ifindex)
                                                : pbl_net__route(group);

  return nif != nullptr && !nif->loopback ? nif : nullptr;
}

static bool prv_group_valid(const struct pbl_net__sock *sk, const struct pbl_net_sockaddr *group) {
  if (group->family != sk->family) {
    return false;
  }

  return group->family == PBL_NET_IPV4 ? pbl_net__ipv4_is_mcast(&group->ipv4)
                                       : pbl_net__ipv6_is_mcast(&group->ipv6);
}

int pbl_net__udp_join(struct pbl_net__sock *sk, const struct pbl_net_sockaddr *group) {
  struct pbl_net__if *nif;
  int i;

  if (!prv_group_valid(sk, group)) {
    return -EINVAL;
  }

  nif = prv_group_if(sk, group);
  if (nif == nullptr) {
    return -ENODEV;
  }

  i = pbl_net__mcast_find(nif, group);
  if (i >= 0 && (sk->groups[nif->index - 1U] & (1UL << i)) != 0U) {
    return -EADDRINUSE;
  }

  i = pbl_net__mcast_join(nif, group);
  if (i < 0) {
    return i;
  }
  sk->groups[nif->index - 1U] |= 1UL << i;

  return 0;
}

int pbl_net__udp_leave(struct pbl_net__sock *sk, const struct pbl_net_sockaddr *group) {
  struct pbl_net__if *nif;
  int i;

  if (!prv_group_valid(sk, group)) {
    return -EINVAL;
  }

  nif = prv_group_if(sk, group);
  if (nif == nullptr) {
    return -ENODEV;
  }

  i = pbl_net__mcast_find(nif, group);
  if (i < 0 || (sk->groups[nif->index - 1U] & (1UL << i)) == 0U) {
    return -EADDRNOTAVAIL;
  }

  sk->groups[nif->index - 1U] &= ~(1UL << i);
  pbl_net__mcast_leave(nif, i);

  return 0;
}

int pbl_net__udp_open(uint8_t family, int fd) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__socks); i++) {
    struct pbl_net__sock *sk = &pbl_net__socks[i];

    // Set in place: a whole socket, with its buffer, is too big for a caller's stack
    if (!sk->used) {
      memset(sk, 0, sizeof(*sk));
      sk->used = true;
      sk->fd = (int8_t)fd;
      sk->family = family;
      sk->local.family = family;
      sk->peer.family = family;
      return (int)i;
    }
  }

  return -EMFILE;
}

static bool prv_port_taken(uint8_t family, uint16_t port) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__socks); i++) {
    const struct pbl_net__sock *o = &pbl_net__socks[i];

    if (o->used && o->family == family && o->local.port == port) {
      return true;
    }
  }

  return false;
}

// A dynamic port from a random point on (RFC 6056, algorithm 1)
static int prv_pick_port(uint8_t family, uint16_t *port) {
  uint32_t r;
  int ret;

  ret = pbl_net__random_u32(&r);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < PORT_DYNAMIC_COUNT; i++) {
    uint16_t p = (uint16_t)(PORT_DYNAMIC_FIRST + (r + i) % PORT_DYNAMIC_COUNT);

    if (!prv_port_taken(family, p)) {
      *port = p;
      return 0;
    }
  }

  return -EAGAIN;
}

int pbl_net__udp_bind(struct pbl_net__sock *sk, const struct pbl_net_sockaddr *addr) {
  uint16_t port = addr->port;
  int ret;

  if (addr->family != sk->family) {
    return -EAFNOSUPPORT;
  }

  if (sk->local.port != 0U) {
    return -EINVAL;
  }

  if (!prv_addr_any(addr) && pbl_net__owner(addr) == nullptr) {
    return -EADDRNOTAVAIL;
  }

  if (port == 0U) {
    ret = prv_pick_port(sk->family, &port);
    if (ret != 0) {
      return ret;
    }
  } else if (prv_port_taken(sk->family, port)) {
    return -EADDRINUSE;
  }

  sk->local = *addr;
  sk->local.port = port;

  return 0;
}

/* Input */

// The one socket that takes a datagram: one socket of a family holds a port
static struct pbl_net__sock *prv_lookup(const struct pbl_net__if *nif,
                                        const struct pbl_net_sockaddr *src,
                                        const struct pbl_net_sockaddr *dst) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__socks); i++) {
    struct pbl_net__sock *sk = &pbl_net__socks[i];

    if (!sk->used || sk->family != dst->family || sk->local.port != dst->port) {
      continue;
    }

    if (!prv_addr_any(&sk->local) && !prv_addr_eq(&sk->local, dst)) {
      return nullptr;
    }

    if (sk->ifindex != 0U && sk->ifindex != nif->index) {
      return nullptr;
    }

    if (sk->connected && (sk->peer.port != src->port || !prv_addr_eq(&sk->peer, src))) {
      return nullptr;
    }

    return sk;
  }

  return nullptr;
}

// Returns the payload of a valid datagram, NULL else
static const uint8_t *prv_parse(struct pbl_net__buf *b, struct pbl_net_sockaddr *src,
                                struct pbl_net_sockaddr *dst, size_t *len) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  uint16_t ulen, cksum;

  src->port = pbl_net__rd_be16(&rd);
  dst->port = pbl_net__rd_be16(&rd);
  ulen = pbl_net__rd_be16(&rd);
  cksum = pbl_net__rd_be16(&rd);

  if (!pbl_net__rd_ok(&rd) || ulen != b->len || dst->port == 0U) {
    return nullptr;
  }

  if (cksum == 0U ? src->family == PBL_NET_IPV6
                  : prv_cksum(src, dst, pbl_net__buf_data(b), b->len) != 0U) {
    return nullptr;
  }

  *len = (size_t)ulen - PBL_NET__UDP_HDR_LEN;

  return &pbl_net__buf_data(b)[PBL_NET__UDP_HDR_LEN];
}

void pbl_net__udp4_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv4_info *ip) {
  struct pbl_net_sockaddr src = {.family = PBL_NET_IPV4, .ipv4 = ip->src};
  struct pbl_net_sockaddr dst = {.family = PBL_NET_IPV4, .ipv4 = ip->dst};
  struct pbl_net__sock *sk;
  const uint8_t *data;
  size_t len;

  data = prv_parse(b, &src, &dst, &len);
  if (data == nullptr) {
    nif->stats.rx_dropped++;
    pbl_net__buf_free(b);
    return;
  }

  // Replies of DHCP servers, which come before we have an address
  if (dst.port == PORT_DHCP_CLIENT && src.port == PORT_DHCP_SERVER && pbl_net__dhcp_running(nif)) {
    pbl_net__dhcp_input(nif, data, len);
    pbl_net__buf_free(b);
    return;
  }

#ifdef CONFIG_NET_DHCP_SERVER
  // Requests of the hosts on the link, which come before they have an address
  if (dst.port == PORT_DHCP_SERVER && src.port == PORT_DHCP_CLIENT &&
      pbl_net__dhcp_server_on(nif)) {
    pbl_net__dhcp_server_input(nif, data, len);
    pbl_net__buf_free(b);
    return;
  }
  if (pbl_get_be32(ip->src.b) == 0U) {
    nif->stats.rx_dropped++;
    pbl_net__buf_free(b);
    return;
  }
#endif

#ifdef CONFIG_NET_MDNS
  // Multicast DNS from the link, to the group or to us
  if (dst.port == PBL_NET__MDNS_PORT && pbl_net__mdns_on(nif)) {
    if (ip->mcast || pbl_net__ipv4_on_link(nif, &ip->src)) {
      pbl_net__mdns_input(nif, &src, &dst, data, len);
    }
    pbl_net__buf_free(b);
    return;
  }
#endif

  src.scope = nif->index;
  sk = prv_lookup(nif, &src, &dst);
  if (sk != nullptr) {
    prv_deliver(sk, &src, data, len);
  } else {
    pbl_net__icmpv4_unreachable(nif, ip, PBL_NET__ICMP_UNREACH_PORT);
  }

  pbl_net__buf_free(b);
}

void pbl_net__udp6_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv6_info *ip) {
  struct pbl_net_sockaddr src = {.family = PBL_NET_IPV6, .ipv6 = ip->src};
  struct pbl_net_sockaddr dst = {.family = PBL_NET_IPV6, .ipv6 = ip->dst};
  struct pbl_net__sock *sk;
  const uint8_t *data;
  size_t len;

  data = prv_parse(b, &src, &dst, &len);
  if (data == nullptr) {
    nif->stats.rx_dropped++;
    pbl_net__buf_free(b);
    return;
  }

#ifdef CONFIG_NET_MDNS
  if (dst.port == PBL_NET__MDNS_PORT && pbl_net__mdns_on(nif)) {
    if (ip->mcast || pbl_net__ipv6_is_link_local(&ip->src)) {
      pbl_net__mdns_input(nif, &src, &dst, data, len);
    }
    pbl_net__buf_free(b);
    return;
  }
#endif

  src.scope = nif->index;
  sk = prv_lookup(nif, &src, &dst);
  if (sk != nullptr) {
    prv_deliver(sk, &src, data, len);
  } else {
    pbl_net__icmpv6_unreachable(nif, ip, PBL_NET__ICMPV6_UNREACH_PORT);
  }

  pbl_net__buf_free(b);
}

/* Output */

static bool prv_dst_valid(const struct pbl_net_sockaddr *to) {
  if (to->port == 0U || prv_addr_any(to)) {
    return false;
  }

  return true;
}

int pbl_net__udp_output(struct pbl_net__if *nif, const struct pbl_net_sockaddr *from,
                        const struct pbl_net_sockaddr *to, const void *data, size_t len,
                        uint8_t ttl) {
  struct pbl_net_sockaddr src = {.family = from->family};
  size_t max;
  struct pbl_net__buf *b;
  uint8_t *p;
  int ret;

  max = (size_t)pbl_net__pmtu(nif, to) -
        (from->family == PBL_NET_IPV4 ? PBL_NET__IPV4_HDR_LEN : PBL_NET__IPV6_HDR_LEN);
  if (len > max - PBL_NET__UDP_HDR_LEN) {
    return -EMSGSIZE;
  }

  if (!prv_addr_any(from)) {
    if (!pbl_net__if_sends_from(nif, from)) {
      return -EADDRNOTAVAIL;
    }
    src = *from;
  } else if (from->family == PBL_NET_IPV4) {
    if (!nif->ipv4_set) {
      return -EADDRNOTAVAIL;
    }
    src.ipv4 = *pbl_net__ipv4_src(nif, &to->ipv4);
  } else {
    ret = pbl_net__ipv6_select_src(nif, &to->ipv6, &src.ipv6);
    if (ret != 0) {
      return ret;
    }
  }

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return -ENOBUFS;
  }

  p = pbl_net__buf_put(b, PBL_NET__UDP_HDR_LEN + len);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return -EMSGSIZE;
  }

  pbl_put_be16(from->port, &p[0]);
  pbl_put_be16(to->port, &p[2]);
  pbl_put_be16((uint16_t)(PBL_NET__UDP_HDR_LEN + len), &p[4]);
  pbl_put_be16(0U, &p[6]);
  memcpy(&p[PBL_NET__UDP_HDR_LEN], data, len);

  if (!pbl_net__tx_csum(nif, b)) {
    uint16_t cksum = prv_cksum(&src, to, p, PBL_NET__UDP_HDR_LEN + len);

    // A computed zero is sent as all ones: zero means none
    pbl_put_be16(cksum != 0U ? cksum : 0xFFFFU, &p[6]);
  }

  if (from->family == PBL_NET_IPV4) {
    ret = pbl_net__ipv4_output_ttl(nif, b, PBL_NET__IP_PROTO_UDP, &src.ipv4, &to->ipv4, ttl);
  } else {
    // Datagrams to groups stay on the link, as with IPv4
    if (ttl == 0U && pbl_net__ipv6_is_mcast(&to->ipv6)) {
      ttl = 1U;
    }
    ret = pbl_net__ipv6_output(nif, b, PBL_NET__IP_PROTO_UDP, &src.ipv6, &to->ipv6, ttl, nullptr);
  }

  return ret == 0 ? (int)len : ret;
}

int pbl_net__udp_send(struct pbl_net__sock *sk, const void *data, size_t len,
                      const struct pbl_net_sockaddr *to) {
  struct pbl_net__if *nif;
  int ret;

  if (to->family != sk->family) {
    return -EAFNOSUPPORT;
  }

  if (!prv_dst_valid(to)) {
    return -EINVAL;
  }

  nif = sk->ifindex != 0U ? pbl_net__if_get(sk->ifindex) : pbl_net__route(to);
  if (nif == nullptr) {
    return -EADDRNOTAVAIL;
  }
  if (pbl_net__is_loopback(to) && !nif->loopback) {
    return -EINVAL;
  }
  if (!nif->link_up) {
    return -ENETDOWN;
  }

  if (sk->local.port == 0U) {
    ret = pbl_net__udp_bind(sk, &(struct pbl_net_sockaddr){.family = sk->family});
    if (ret != 0) {
      return ret;
    }
  }

  return pbl_net__udp_output(nif, &sk->local, to, data, len, 0U);
}
