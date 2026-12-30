/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "cksum.h"
#include "net_private.h"
#include "rate.h"
#include "rd.h"

#include <string.h>

#define ICMP_ECHO_REPLY   0U
#define ICMP_UNREACH      3U
#define ICMP_ECHO_REQUEST 8U
#define ICMP_HDR_LEN      8U

#define ICMP_UNREACH_FRAG_NEEDED 4U

// An error quotes as much of the packet as keeps it within 576 bytes (RFC 1812)
#define ERROR_MAX_LEN 576U

#define RATE_PER_S 100U
#define BURST      20U

static struct pbl_net__rate s_rate;

void pbl_net__icmpv4_reset(void) {
  pbl_net__rate_init(&s_rate, BURST);
}

static void prv_echo_reply(struct pbl_net__if *nif, const struct pbl_net__buf *req,
                           const struct pbl_net__ipv4_info *ip) {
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
  p[0] = ICMP_ECHO_REPLY;
  pbl_put_be16(0U, &p[2]);
  if (!pbl_net__tx_csum(nif, b)) {
    pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, p, req->len)), &p[2]);
  }

  (void)pbl_net__ipv4_output(nif, b, PBL_NET__IP_PROTO_ICMP, nullptr, &ip->src);
}

// Errors only for packets to our address, so never for broadcasts, and never for ICMP, whose
// errors must not beget errors; at the rate echo replies share
void pbl_net__icmpv4_unreachable(struct pbl_net__if *nif, const struct pbl_net__ipv4_info *ip,
                                 uint8_t code) {
  size_t quote = ip->pkt_len;
  struct pbl_net__buf *b;
  uint8_t *p;

  if (!ip->to_us || ip->proto == PBL_NET__IP_PROTO_ICMP ||
      !pbl_net__rate_take(&s_rate, RATE_PER_S, BURST)) {
    return;
  }

  if (quote > ERROR_MAX_LEN - PBL_NET__IPV4_HDR_LEN - ICMP_HDR_LEN) {
    quote = ERROR_MAX_LEN - PBL_NET__IPV4_HDR_LEN - ICMP_HDR_LEN;
  }

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, ICMP_HDR_LEN + quote);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return;
  }

  memset(p, 0, ICMP_HDR_LEN);
  p[0] = ICMP_UNREACH;
  p[1] = code;
  memcpy(&p[ICMP_HDR_LEN], ip->pkt, quote);
  if (!pbl_net__tx_csum(nif, b)) {
    pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, p, ICMP_HDR_LEN + quote)), &p[2]);
  }

  (void)pbl_net__ipv4_output(nif, b, PBL_NET__IP_PROTO_ICMP, nullptr, &ip->src);
}

// A router could not forward a packet of ours without fragmenting it, which it may not: the MTU
// it could follows the header, then the packet's header and start
static void prv_frag_needed(struct pbl_net__if *nif, const uint8_t *p, size_t len) {
  struct pbl_net_sockaddr src = {.family = PBL_NET_IPV4};
  struct pbl_net_sockaddr dst = {.family = PBL_NET_IPV4};
  const uint8_t *q = &p[ICMP_HDR_LEN];
  uint32_t mtu = pbl_get_be16(&p[6]);
  size_t ihl;

  if (len < ICMP_HDR_LEN + PBL_NET__IPV4_HDR_LEN || (q[0] >> 4) != 4U || mtu == 0U) {
    return;
  }

  ihl = (size_t)(q[0] & 0x0FU) * 4U;
  memcpy(src.ipv4.b, &q[12], 4U);
  memcpy(dst.ipv4.b, &q[16], 4U);
  if (ihl < PBL_NET__IPV4_HDR_LEN || !nif->ipv4_set ||
      memcmp(src.ipv4.b, nif->ipv4_addr.b, 4U) != 0) {
    return;
  }

  // TCP checks that the segment is one of its own in flight
  if (q[9] == PBL_NET__IP_PROTO_TCP) {
    if (len >= ICMP_HDR_LEN + ihl + 8U) {
      const uint8_t *t = &q[ihl];

      src.port = pbl_get_be16(&t[0]);
      dst.port = pbl_get_be16(&t[2]);
      pbl_net__tcp_pmtu(nif, &src, &dst, pbl_get_be32(&t[4]), mtu);
    }
    return;
  }

  (void)pbl_net__pmtu_update(nif, &dst, mtu);
}

void pbl_net__icmpv4_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                           const struct pbl_net__ipv4_info *ip) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  uint8_t type = pbl_net__rd_u8(&rd);
  uint8_t code = pbl_net__rd_u8(&rd);

  (void)pbl_net__rd_skip(&rd, ICMP_HDR_LEN - 2U);

  if (!pbl_net__rd_ok(&rd) ||
      pbl_net__cksum_finish(pbl_net__cksum_add(0U, pbl_net__buf_data(b), b->len)) != 0U) {
    nif->stats.rx_dropped++;
    goto out;
  }

  // Only requests to our own address are answered, never broadcast ones
  if (type == ICMP_ECHO_REQUEST && code == 0U && ip->to_us) {
    prv_echo_reply(nif, b, ip);
  } else if (type == ICMP_ECHO_REPLY && code == 0U && ip->to_us) {
    const uint8_t *p = pbl_net__buf_data(b);

    pbl_net__ping_reply_ipv4(&ip->src, pbl_get_be16(&p[4]), pbl_get_be16(&p[6]));
  } else if (type == ICMP_UNREACH && code == ICMP_UNREACH_FRAG_NEEDED && ip->to_us) {
    prv_frag_needed(nif, pbl_net__buf_data(b), b->len);
  }

out:
  pbl_net__buf_free(b);
}
