/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "cksum.h"
#include "net_private.h"
#include "rate.h"
#include "rd.h"

#include <string.h>

#define ICMP_ECHO_REPLY   0U
#define ICMP_ECHO_REQUEST 8U
#define ICMP_HDR_LEN      8U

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

  (void)pbl_net__ipv4_output(nif, b, PBL_NET__IP_PROTO_ICMP, &ip->src);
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
  }

out:
  pbl_net__buf_free(b);
}
