/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "rate.h"
#include "rd.h"

#include <string.h>

#define ICMPV6_UNREACH      1U
#define ICMPV6_TOO_BIG      2U
#define ICMPV6_ECHO_REQUEST 128U
#define ICMPV6_ECHO_REPLY   129U
#define ICMPV6_MLD_QUERY    130U
#define ICMPV6_ND_RA        134U
#define ICMPV6_ND_NS        135U
#define ICMPV6_ND_NA        136U
#define ICMPV6_HDR_LEN      8U

// An error quotes as much of the packet as keeps it within the minimum MTU (RFC 4443)
#define ERROR_MAX_LEN PBL_NET__IPV6_MIN_MTU

#define RATE_PER_S 100U
#define BURST      20U

static struct pbl_net__rate s_rate;

void pbl_net__icmpv6_reset(void) {
  pbl_net__rate_init(&s_rate, BURST);
}

static void prv_echo_reply(struct pbl_net__if *nif, const struct pbl_net__buf *req,
                           const struct pbl_net__ipv6_info *ip) {
  struct pbl_net__buf *b;
  uint8_t *p;

  if (!pbl_net__rate_take(&s_rate, RATE_PER_S, BURST)) {
    return;
  }

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, req->len);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return;
  }

  memcpy(p, &req->data[req->off], req->len);
  p[0] = ICMPV6_ECHO_REPLY;
  pbl_put_be16(0U, &p[2]);
  if (!pbl_net__tx_csum(nif, b)) {
    pbl_put_be16(pbl_net__ipv6_cksum(&ip->dst, &ip->src, PBL_NET__IP_PROTO_ICMPV6, p, req->len),
                 &p[2]);
  }

  (void)pbl_net__ipv6_output(nif, b, PBL_NET__IP_PROTO_ICMPV6, &ip->dst, &ip->src, 0U, nullptr);
}

// Errors only for packets to one of our addresses, never for those to groups, and never for
// ICMPv6, whose errors must not beget errors; at the rate echo replies share
void pbl_net__icmpv6_unreachable(struct pbl_net__if *nif, const struct pbl_net__ipv6_info *ip,
                                 uint8_t code) {
  size_t quote = ip->pkt_len;
  struct pbl_net__buf *b;
  uint8_t *p;

  if (ip->mcast || pbl_net__ipv6_is_unspecified(&ip->src) ||
      !pbl_net__rate_take(&s_rate, RATE_PER_S, BURST)) {
    return;
  }

  if (quote > ERROR_MAX_LEN - PBL_NET__IPV6_HDR_LEN - ICMPV6_HDR_LEN) {
    quote = ERROR_MAX_LEN - PBL_NET__IPV6_HDR_LEN - ICMPV6_HDR_LEN;
  }

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, ICMPV6_HDR_LEN + quote);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return;
  }

  memset(p, 0, ICMPV6_HDR_LEN);
  p[0] = ICMPV6_UNREACH;
  p[1] = code;
  memcpy(&p[ICMPV6_HDR_LEN], ip->pkt, quote);
  if (!pbl_net__tx_csum(nif, b)) {
    pbl_put_be16(pbl_net__ipv6_cksum(&ip->dst, &ip->src, PBL_NET__IP_PROTO_ICMPV6, p,
                                     ICMPV6_HDR_LEN + quote),
                 &p[2]);
  }

  (void)pbl_net__ipv6_output(nif, b, PBL_NET__IP_PROTO_ICMPV6, &ip->dst, &ip->src, 0U, nullptr);
}

// A router could not forward a packet of ours, quoted after the MTU it could: the path to its
// destination takes no more
static void prv_too_big(struct pbl_net__if *nif, const uint8_t *p, size_t len) {
  struct pbl_net_sockaddr src = {.family = PBL_NET_IPV6};
  struct pbl_net_sockaddr dst = {.family = PBL_NET_IPV6};
  const uint8_t *q = &p[ICMPV6_HDR_LEN];
  uint32_t mtu = pbl_get_be32(&p[4]);

  if (len < ICMPV6_HDR_LEN + PBL_NET__IPV6_HDR_LEN) {
    return;
  }

  memcpy(src.ipv6.b, &q[8], sizeof(src.ipv6.b));
  memcpy(dst.ipv6.b, &q[24], sizeof(dst.ipv6.b));
  if ((q[0] >> 4) != 6U || pbl_net__ipv6_find_addr(nif, &src.ipv6) == nullptr ||
      pbl_net__ipv6_is_mcast(&dst.ipv6)) {
    return;
  }

  // TCP checks that the segment is one of its own in flight
  if (q[6] == PBL_NET__IP_PROTO_TCP) {
    if (len >= ICMPV6_HDR_LEN + PBL_NET__IPV6_HDR_LEN + 8U) {
      const uint8_t *t = &q[PBL_NET__IPV6_HDR_LEN];

      src.port = pbl_get_be16(&t[0]);
      dst.port = pbl_get_be16(&t[2]);
      pbl_net__tcp_pmtu(nif, &src, &dst, pbl_get_be32(&t[4]), mtu);
    }
    return;
  }

  (void)pbl_net__pmtu_update(nif, &dst, mtu);
}

void pbl_net__icmpv6_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                           const struct pbl_net__ipv6_info *ip) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  uint8_t type = pbl_net__rd_u8(&rd);

  (void)pbl_net__rd_skip(&rd, 3U);

  if (!pbl_net__rd_ok(&rd) || pbl_net__ipv6_cksum(&ip->src, &ip->dst, PBL_NET__IP_PROTO_ICMPV6,
                                                  pbl_net__buf_data(b), b->len) != 0U) {
    goto drop;
  }

  // Only duplicate address checks come from no address
  if (pbl_net__ipv6_is_unspecified(&ip->src) && type != ICMPV6_ND_NS) {
    goto drop;
  }

  switch (type) {
    case ICMPV6_ECHO_REQUEST:
      // Only requests to our own addresses are answered, never those to groups
      if (!ip->mcast && b->len >= ICMPV6_HDR_LEN) {
        prv_echo_reply(nif, b, ip);
      }
      break;
    case ICMPV6_ECHO_REPLY:
      if (!ip->mcast && b->len >= ICMPV6_HDR_LEN) {
        const uint8_t *p = pbl_net__buf_data(b);

        pbl_net__ping_reply_ipv6(&ip->src, pbl_get_be16(&p[4]), pbl_get_be16(&p[6]));
      }
      break;
    case ICMPV6_TOO_BIG:
      if (!ip->mcast) {
        prv_too_big(nif, pbl_net__buf_data(b), b->len);
      }
      break;
    case ICMPV6_ND_RA:
    case ICMPV6_ND_NS:
    case ICMPV6_ND_NA:
      pbl_net__nd_input(nif, b, ip);
      return;
    case ICMPV6_MLD_QUERY:
      pbl_net__mld_input(nif, b, ip);
      return;
    default:
      // Redirects are not taken: the routers we use are those that advertise themselves
      break;
  }

  pbl_net__buf_free(b);
  return;

drop:
  nif->stats.rx_dropped++;
  pbl_net__buf_free(b);
}
