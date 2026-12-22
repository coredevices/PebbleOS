/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "cksum.h"
#include "net_private.h"
#include "random.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#define IPV4_VERSION   4U
#define IPV4_FLAG_DF   0x4000U
#define IPV4_FLAG_MF   0x2000U
#define IPV4_FRAG_MASK 0x1FFFU
#define IPV4_TTL       64U
// Datagrams to groups stay on the link, as other hosts keep them by default
#define IPV4_MCAST_TTL 1U

#define OPT_EOL          0U
#define OPT_NOP          1U
#define OPT_LSRR         0x83U
#define OPT_SSRR         0x89U
#define OPT_ROUTER_ALERT 0x94U
#define OPT_RA_LEN       4U

static bool prv_eq(const struct pbl_net_ipv4_addr *a, const struct pbl_net_ipv4_addr *b) {
  return memcmp(a->b, b->b, sizeof(a->b)) == 0;
}

bool pbl_net__ipv4_on_link(const struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *addr) {
  for (size_t i = 0U; i < sizeof(addr->b); i++) {
    if ((addr->b[i] & nif->ipv4_mask.b[i]) != (nif->ipv4_addr.b[i] & nif->ipv4_mask.b[i])) {
      return false;
    }
  }

  return true;
}

bool pbl_net__ipv4_is_broadcast(const struct pbl_net__if *nif,
                                const struct pbl_net_ipv4_addr *addr) {
  bool host_all_ones = true;
  bool limited = true;

  for (size_t i = 0U; i < sizeof(addr->b); i++) {
    limited = limited && addr->b[i] == 0xFFU;
    host_all_ones = host_all_ones && (addr->b[i] | nif->ipv4_mask.b[i]) == 0xFFU;
  }

  // A link to one peer has no network to broadcast to
  return limited ||
         (nif->ipv4_set && !nif->p2p && host_all_ones && pbl_net__ipv4_on_link(nif, addr));
}

// Options are skipped, but source routes, which would have replies go the way they name
static bool prv_options(const uint8_t *p, size_t len) {
  size_t i = 0U;

  while (i < len) {
    uint8_t type = p[i];
    size_t opt_len;

    if (type == OPT_EOL) {
      break;
    }
    if (type == OPT_NOP) {
      i++;
      continue;
    }
    if (i + 1U >= len) {
      return false;
    }
    opt_len = p[i + 1U];
    if (opt_len < 2U || i + opt_len > len || type == OPT_LSRR || type == OPT_SSRR) {
      return false;
    }
    i += opt_len;
  }

  return true;
}

// Sources that cannot send to us: unspecified, loopback, multicast, broadcast and reserved
static bool prv_martian_src(const struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *src) {
  return src->b[0] == 0U || src->b[0] == 127U || src->b[0] >= 224U ||
         pbl_net__ipv4_is_broadcast(nif, src) || (nif->ipv4_set && prv_eq(src, &nif->ipv4_addr));
}

// Hosts without an address yet: IGMP queriers, and DHCP clients of our server, which UDP sorts
static bool prv_unspecified_ok(const struct pbl_net__if *nif, uint8_t proto) {
#ifdef CONFIG_NET_DHCP_SERVER
  if (proto == PBL_NET__IP_PROTO_UDP && pbl_net__dhcp_server_on(nif)) {
    return true;
  }
#else
  (void)nif;
#endif

  return proto == PBL_NET__IP_PROTO_IGMP;
}

void pbl_net__ipv4_input(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  uint8_t vihl = pbl_net__rd_u8(&rd);
  size_t hdr_len = (size_t)(vihl & 0x0FU) * 4U;
  struct pbl_net__ipv4_info info = {0};
  uint16_t total_len, frag;

  (void)pbl_net__rd_u8(&rd);
  total_len = pbl_net__rd_be16(&rd);
  (void)pbl_net__rd_be16(&rd);
  frag = pbl_net__rd_be16(&rd);
  info.ttl = pbl_net__rd_u8(&rd);
  info.proto = pbl_net__rd_u8(&rd);
  (void)pbl_net__rd_be16(&rd);
  const uint8_t *src = pbl_net__rd_bytes(&rd, 4U);
  const uint8_t *dst = pbl_net__rd_bytes(&rd, 4U);

  // Fragments are not taken: no reassembly to exhaust
  if (!pbl_net__rd_ok(&rd) || (vihl >> 4) != IPV4_VERSION || hdr_len < PBL_NET__IPV4_HDR_LEN ||
      total_len < hdr_len || total_len > b->len || (frag & (IPV4_FLAG_MF | IPV4_FRAG_MASK)) != 0U ||
      pbl_net__cksum_finish(pbl_net__cksum_add(0U, pbl_net__buf_data(b), hdr_len)) != 0U ||
      !prv_options(&pbl_net__buf_data(b)[PBL_NET__IPV4_HDR_LEN], hdr_len - PBL_NET__IPV4_HDR_LEN)) {
    goto drop;
  }

  memcpy(info.src.b, src, sizeof(info.src.b));
  memcpy(info.dst.b, dst, sizeof(info.dst.b));

  if (nif->loopback) {
    // From the stack itself, to any of its addresses
    info.to_us = pbl_net__ipv4_owner(&info.dst) != nullptr;
    if (!info.to_us) {
      goto drop;
    }
  } else {
    if (prv_martian_src(nif, &info.src) &&
        (pbl_get_be32(info.src.b) != 0U || !prv_unspecified_ok(nif, info.proto))) {
      goto drop;
    }

    info.to_us = nif->ipv4_set && prv_eq(&info.dst, &nif->ipv4_addr);
    info.mcast = pbl_net__ipv4_is_mcast(&info.dst) && pbl_net__mcast_joined4(nif, &info.dst);
    if (!info.to_us && !info.mcast && !pbl_net__ipv4_is_broadcast(nif, &info.dst)) {
      goto drop;
    }
  }

  // Link layer padding goes, then the header
  (void)pbl_net__buf_trim(b, total_len);
  info.pkt = pbl_net__buf_data(b);
  info.pkt_len = total_len;
  (void)pbl_net__buf_pull(b, hdr_len);

  switch (info.proto) {
    case PBL_NET__IP_PROTO_ICMP:
      pbl_net__icmpv4_input(nif, b, &info);
      return;
    case PBL_NET__IP_PROTO_UDP:
      pbl_net__udp4_input(nif, b, &info);
      return;
    case PBL_NET__IP_PROTO_TCP:
      pbl_net__tcp4_input(nif, b, &info);
      return;
    case PBL_NET__IP_PROTO_IGMP:
      pbl_net__igmp_input(nif, b, &info);
      return;
    default:
      break;
  }

drop:
  nif->stats.rx_dropped++;
  pbl_net__buf_free(b);
}

uint16_t pbl_net__ipv4_cksum(const struct pbl_net_ipv4_addr *src,
                             const struct pbl_net_ipv4_addr *dst, uint8_t proto, const void *data,
                             size_t len) {
  uint8_t tail[4] = {0U, proto};
  uint32_t sum;

  pbl_put_be16((uint16_t)len, &tail[2]);
  sum = pbl_net__cksum_add(0U, src->b, sizeof(src->b));
  sum = pbl_net__cksum_add(sum, dst->b, sizeof(dst->b));
  sum = pbl_net__cksum_add(sum, tail, sizeof(tail));
  sum = pbl_net__cksum_add(sum, data, len);

  return pbl_net__cksum_finish(sum);
}

// Pushes the header of a packet from @p src to @p dst, with a TTL of @p ttl or the default for
// none, and a router alert if asked
static int prv_header(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                      const struct pbl_net_ipv4_addr *src, const struct pbl_net_ipv4_addr *dst,
                      uint8_t ttl, bool router_alert) {
  size_t hdr_len = PBL_NET__IPV4_HDR_LEN + (router_alert ? OPT_RA_LEN : 0U);
  size_t total_len = (size_t)b->len + hdr_len;
  uint32_t id;
  uint8_t *h;

  if (total_len > nif->mtu || pbl_net__random_u32(&id) != 0) {
    return -EMSGSIZE;
  }

  h = pbl_net__buf_push(b, hdr_len);
  if (h == nullptr) {
    return -EMSGSIZE;
  }

  // Never fragmented: the ID only has to differ between packets
  h[0] = (IPV4_VERSION << 4) | (uint8_t)(hdr_len / 4U);
  h[1] = 0U;
  pbl_put_be16((uint16_t)total_len, &h[2]);
  pbl_put_be16((uint16_t)id, &h[4]);
  pbl_put_be16(IPV4_FLAG_DF, &h[6]);
  h[8] = ttl != 0U ? ttl : pbl_net__ipv4_is_mcast(dst) ? IPV4_MCAST_TTL : IPV4_TTL;
  h[9] = proto;
  pbl_put_be16(0U, &h[10]);
  memcpy(&h[12], src->b, 4U);
  memcpy(&h[16], dst->b, 4U);
  if (router_alert) {
    h[20] = OPT_ROUTER_ALERT;
    h[21] = OPT_RA_LEN;
    h[22] = 0U;
    h[23] = 0U;
  }
  // The controller only fills in the checksum of a header without options
  if ((b->flags & PBL_NET__BUF_TX_CSUM) == 0U || router_alert) {
    pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, h, hdr_len)), &h[10]);
  }

  return 0;
}

void pbl_net__ipv4_set_addr(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *addr,
                            const struct pbl_net_ipv4_addr *mask,
                            const struct pbl_net_ipv4_addr *gw) {
  static const struct pbl_net_ipv4_addr none;

  if (nif->ipv4_set && (addr == nullptr || !prv_eq(addr, &nif->ipv4_addr))) {
    pbl_net__tcp_addr_gone(
        &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .ipv4 = nif->ipv4_addr});
  }

  nif->ipv4_set = addr != nullptr;
  nif->ipv4_addr = addr != nullptr ? *addr : none;
  nif->ipv4_mask = addr != nullptr ? *mask : none;
  nif->ipv4_gw = addr != nullptr && gw != nullptr ? *gw : none;
  pbl_net__event(nif, PBL_NET_EVENT_IPV4);
}

const struct pbl_net_ipv4_addr *pbl_net__ipv4_src(const struct pbl_net__if *nif,
                                                  const struct pbl_net_ipv4_addr *dst) {
  return nif->loopback ? dst : &nif->ipv4_addr;
}

// Groups are on the link: no gateway, their MAC address mapped from them
static int prv_mcast_output(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                            const struct pbl_net_ipv4_addr *src,
                            const struct pbl_net_ipv4_addr *dst, uint8_t ttl, bool router_alert) {
  uint8_t mac[PBL_NET__MAC_LEN];
  int ret;

  ret = prv_header(nif, b, proto, src, dst, ttl, router_alert);
  if (ret != 0) {
    nif->stats.tx_dropped++;
    pbl_net__buf_free(b);
    return ret;
  }
  if (nif->p2p) {
    return nif->ops->send(nif, b);
  }
  pbl_net__ipv4_mcast_mac(dst, mac);

  return pbl_net__eth_output(nif, b, mac, PBL_NET__ETHERTYPE_IPV4);
}

int pbl_net__ipv4_output(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                         const struct pbl_net_ipv4_addr *src, const struct pbl_net_ipv4_addr *dst) {
  return pbl_net__ipv4_output_ttl(nif, b, proto, src, dst, 0U);
}

int pbl_net__ipv4_output_ttl(struct pbl_net__if *nif, struct pbl_net__buf *b, uint8_t proto,
                             const struct pbl_net_ipv4_addr *src,
                             const struct pbl_net_ipv4_addr *dst, uint8_t ttl) {
  const struct pbl_net_ipv4_addr *next_hop = dst;
  int ret;

  if (!nif->ipv4_set) {
    nif->stats.tx_dropped++;
    pbl_net__buf_free(b);
    return -EADDRNOTAVAIL;
  }

  if (src == nullptr) {
    src = pbl_net__ipv4_src(nif, dst);
  }

  if (nif->loopback || nif->p2p) {
    ret = prv_header(nif, b, proto, src, dst, ttl, false);
    if (ret != 0) {
      nif->stats.tx_dropped++;
      pbl_net__buf_free(b);
      return ret;
    }

    return nif->ops->send(nif, b);
  }

  if (pbl_net__ipv4_is_mcast(dst)) {
    return prv_mcast_output(nif, b, proto, src, dst, ttl, false);
  }

  // Link-local destinations are on the link whatever our address (RFC 3927 2.6.2)
  if (!pbl_net__ipv4_is_broadcast(nif, dst) && !pbl_net__ipv4_on_link(nif, dst) &&
      !(dst->b[0] == 169U && dst->b[1] == 254U)) {
    if (nif->ipv4_gw.b[0] == 0U) {
      nif->stats.tx_dropped++;
      pbl_net__buf_free(b);
      return -ENETUNREACH;
    }
    next_hop = &nif->ipv4_gw;
  }

  ret = prv_header(nif, b, proto, src, dst, ttl, false);
  if (ret != 0) {
    nif->stats.tx_dropped++;
    pbl_net__buf_free(b);
    return ret;
  }

  return pbl_net__arp_output(nif, b, next_hop);
}

int pbl_net__ipv4_output_unconfigured(struct pbl_net__if *nif, struct pbl_net__buf *b,
                                      uint8_t proto) {
  static const uint8_t broadcast[PBL_NET__MAC_LEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  int ret;

  ret = prv_header(nif, b, proto, &(struct pbl_net_ipv4_addr){0},
                   &(struct pbl_net_ipv4_addr){{0xFF, 0xFF, 0xFF, 0xFF}}, 0U, false);
  if (ret != 0) {
    nif->stats.tx_dropped++;
    pbl_net__buf_free(b);
    return ret;
  }

  return pbl_net__eth_output(nif, b, broadcast, PBL_NET__ETHERTYPE_IPV4);
}

int pbl_net__ipv4_output_igmp(struct pbl_net__if *nif, struct pbl_net__buf *b,
                              const struct pbl_net_ipv4_addr *dst) {
  return prv_mcast_output(nif, b, PBL_NET__IP_PROTO_IGMP, &nif->ipv4_addr, dst, 0U, true);
}
