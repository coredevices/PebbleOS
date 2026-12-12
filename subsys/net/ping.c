/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "cksum.h"
#include "net_private.h"
#include "random.h"

#include <errno.h>
#include <string.h>

#include <pbl/util/byteorder.h>

#define ICMP_ECHO_REQUEST   8U
#define ICMPV6_ECHO_REQUEST 128U
#define ICMP_HDR_LEN        8U

// The echo request awaiting its reply, if any
static struct {
  bool active;
  bool v6;
  uint16_t id;
  uint16_t seq;
  struct pbl_net_ipv4_addr dst4;
  struct pbl_net_ipv6_addr dst6;
  void (*done)(void);
} s_ping;

void pbl_net__ping_reset(void) {
  s_ping = (typeof(s_ping)){0};
}

// An echo request of @p len data bytes, its checksum left to fill
static struct pbl_net__buf *prv_request(struct pbl_net__if *nif, uint8_t type, uint16_t seq,
                                        size_t len, uint8_t **p) {
  struct pbl_net__buf *b;
  uint32_t id;

  if (pbl_net__random_u32(&id) != 0) {
    return nullptr;
  }

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return nullptr;
  }

  *p = pbl_net__buf_put(b, ICMP_HDR_LEN + len);
  if (*p == nullptr) {
    pbl_net__buf_free(b);
    return nullptr;
  }

  (*p)[0] = type;
  (*p)[1] = 0U;
  pbl_put_be16(0U, &(*p)[2]);
  pbl_put_be16((uint16_t)id, &(*p)[4]);
  pbl_put_be16(seq, &(*p)[6]);
  for (size_t i = 0U; i < len; i++) {
    (*p)[ICMP_HDR_LEN + i] = (uint8_t)i;
  }

  s_ping.id = (uint16_t)id;
  s_ping.seq = seq;

  return b;
}

int pbl_net__ping_ipv4(struct pbl_net__if *nif, const struct pbl_net_ipv4_addr *dst, uint16_t seq,
                       size_t len, void (*done)(void)) {
  struct pbl_net__buf *b;
  uint8_t *p;
  int ret;

  if (s_ping.active) {
    return -EBUSY;
  }
  if (len > nif->mtu - PBL_NET__IPV4_HDR_LEN - ICMP_HDR_LEN) {
    return -EMSGSIZE;
  }

  b = prv_request(nif, ICMP_ECHO_REQUEST, seq, len, &p);
  if (b == nullptr) {
    return -ENOBUFS;
  }
  if (!pbl_net__tx_csum(nif, b)) {
    pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, p, b->len)), &p[2]);
  }

  ret = pbl_net__ipv4_output(nif, b, PBL_NET__IP_PROTO_ICMP, nullptr, dst);
  if (ret == 0) {
    s_ping.active = true;
    s_ping.v6 = false;
    s_ping.dst4 = *dst;
    s_ping.done = done;
  }

  return ret;
}

int pbl_net__ping_ipv6(struct pbl_net__if *nif, const struct pbl_net_ipv6_addr *dst, uint16_t seq,
                       size_t len, void (*done)(void)) {
  struct pbl_net_ipv6_addr src;
  struct pbl_net__buf *b;
  uint8_t *p;
  int ret;

  if (s_ping.active) {
    return -EBUSY;
  }
  if (len > nif->ipv6_mtu - PBL_NET__IPV6_HDR_LEN - ICMP_HDR_LEN) {
    return -EMSGSIZE;
  }

  ret = pbl_net__ipv6_select_src(nif, dst, &src);
  if (ret != 0) {
    return ret;
  }

  b = prv_request(nif, ICMPV6_ECHO_REQUEST, seq, len, &p);
  if (b == nullptr) {
    return -ENOBUFS;
  }
  if (!pbl_net__tx_csum(nif, b)) {
    pbl_put_be16(pbl_net__ipv6_cksum(&src, dst, PBL_NET__IP_PROTO_ICMPV6, p, b->len), &p[2]);
  }

  ret = pbl_net__ipv6_output(nif, b, PBL_NET__IP_PROTO_ICMPV6, &src, dst, 0U, nullptr);
  if (ret == 0) {
    s_ping.active = true;
    s_ping.v6 = true;
    s_ping.dst6 = *dst;
    s_ping.done = done;
  }

  return ret;
}

void pbl_net__ping_end(void) {
  s_ping.active = false;
  s_ping.done = nullptr;
}

static void prv_reply(uint16_t id, uint16_t seq) {
  if (id != s_ping.id || seq != s_ping.seq) {
    return;
  }

  s_ping.active = false;
  if (s_ping.done != nullptr) {
    s_ping.done();
  }
}

void pbl_net__ping_reply_ipv4(const struct pbl_net_ipv4_addr *src, uint16_t id, uint16_t seq) {
  if (s_ping.active && !s_ping.v6 && memcmp(src->b, s_ping.dst4.b, sizeof(src->b)) == 0) {
    prv_reply(id, seq);
  }
}

void pbl_net__ping_reply_ipv6(const struct pbl_net_ipv6_addr *src, uint16_t id, uint16_t seq) {
  if (s_ping.active && s_ping.v6 && pbl_net__ipv6_eq(src, &s_ping.dst6)) {
    prv_reply(id, seq);
  }
}
