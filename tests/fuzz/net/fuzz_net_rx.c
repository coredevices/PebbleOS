/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "buf.h"
#include "cksum.h"
#include "net_private.h"
#include "random.h"
#include "rd.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/drivers/rng.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/time.h>
#include <pbl/net/mdns.h>
#include <pbl/net/socket.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

// The receive path of the stack, fed frames on either of two interfaces and the passing of time
// by the fuzzer, with a deterministic clock and random numbers. Every frame the stack sends is
// checked, and every buffer must come back once its state is reset.
//
// The input is a configuration byte, then operations, each an opcode byte and its operand. A
// frame is for the second interface if the opcode byte has its top bit set:
//   frame:        a 16-bit length and the frame, injected as it is
//   fixed frame:  the same, with its IP length and its IPv4, ICMP and ICMPv6 checksums made right
//                 first, so that mutations get past them
//   time:         a byte, times 20 ms to let pass before the timers run
//   TCP frame:    a fixed frame whose TCP sequence and acknowledgment numbers follow the last
//                 segment the stack sent, as its peer would, so that connections go on

#define OP_FRAME       0U
#define OP_FIXED_FRAME 1U
#define OP_TIME        2U
#define OP_TCP_FRAME   3U
#define OP_COUNT       4U
// With a frame, on the second interface
#define OP_SECOND_IF 0x80U

#define CFG_TX_CSUM  0x01U
#define CFG_LL_READY 0x02U
#define CFG_DHCP     0x04U

#define ETH_HDR_LEN   14U
#define MAX_EXT_HDRS  4U
#define PROTO_DSTOPTS 60U
#define PROTO_ROUTING 43U

// A finding: what failed, then a crash for the fuzzer to keep the input
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
      abort();                                                                 \
    }                                                                          \
  } while (0)

#define ECHO_PORT 7U

#define s_nif  (pbl_net__ifs[0])
#define s_nif2 (pbl_net__ifs[1])
static uint64_t s_now_ms;
// UDP echo sockets, so datagrams taken are sent back
static int s_echo[2];

// TCP echo: listeners, and the connections they accepted
#define TCP_PORT 80U
static int s_listen[2];
static int s_streams[CONFIG_NET_SOCKETS];
static size_t s_num_streams;

// The last TCP segment sent: what a peer acknowledges and expects next
static bool s_have_last;
static uint32_t s_last_seq;
static uint32_t s_last_next;
static uint32_t s_last_ack;

// The transaction of the last DHCP message sent, for replies to follow
static bool s_have_dhcp;
static uint32_t s_dhcp_xid;
static uint32_t s_rng;

static const uint8_t s_our_mac[PBL_NET__MAC_LEN] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
static const uint8_t s_mac2[PBL_NET__MAC_LEN] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x11};

// A failed assertion in the stack is a finding
[[noreturn]] void pbl_panic_bare_at(const char *filename, int line) {
  abort();
}

// The socket layer's kernel objects: nothing waits here
void pbl_sem_init(struct pbl_sem *sem, uint32_t initial, uint32_t limit) {
}

void pbl_sem_give(struct pbl_sem *sem) {
}

int pbl_sem_take(struct pbl_sem *sem, pbl_timeout_t timeout) {
  return -EAGAIN;
}

int pbl_msgq_put(struct pbl_msgq *q, const void *msg, pbl_timeout_t timeout) {
  return 0;
}

uint64_t pbl_uptime_ticks(void) {
  return s_now_ms;
}

pbl_tick_t pbl_ms_to_ticks(uint32_t ms) {
  return ms;
}

bool pbl_net__lock(void) {
  return true;
}

void pbl_net__unlock(void) {
}

void pbl_net__tcp_kick(void) {
}

void pbl_net__event(struct pbl_net__if *nif, uint32_t events) {
}

void pbl_net__mdns_kick(void) {
}

uint64_t pbl_net__now_ms(void) {
  return s_now_ms;
}

const struct pbl_rng *const RNG = nullptr;

// A xorshift, so values differ but every run of an input is the same
int pbl_rng_read(const struct pbl_rng *rng, void *buf, size_t len) {
  uint8_t *out = buf;

  for (size_t i = 0U; i < len; i += sizeof(s_rng)) {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    memcpy(&out[i], &s_rng, len - i < sizeof(s_rng) ? len - i : sizeof(s_rng));
  }

  return 0;
}

// Where the upper layer of an IPv6 packet starts behind its extension headers, and which it is
static bool prv_ipv6_upper(const uint8_t *ip, size_t len, size_t *off, uint8_t *proto) {
  uint8_t next = ip[6];
  size_t o = PBL_NET__IPV6_HDR_LEN;

  for (uint32_t n = 0U; n < MAX_EXT_HDRS; n++) {
    if (next != PBL_NET__IP_PROTO_HOPOPT && next != PROTO_DSTOPTS && next != PROTO_ROUTING) {
      break;
    }
    if (o + 2U > len) {
      return false;
    }
    next = ip[o];
    o += ((size_t)ip[o + 1U] + 1U) * 8U;
  }

  if (o > len) {
    return false;
  }

  *off = o;
  *proto = next;

  return true;
}

static uint16_t prv_ipv6_cksum(const uint8_t *ip, uint8_t proto, const uint8_t *data, size_t len) {
  struct pbl_net_ipv6_addr src, dst;

  memcpy(src.b, &ip[8], sizeof(src.b));
  memcpy(dst.b, &ip[24], sizeof(dst.b));

  return pbl_net__ipv6_cksum(&src, &dst, proto, data, len);
}

static uint16_t prv_udp4_cksum(const uint8_t *ip, const uint8_t *udp, size_t len) {
  uint8_t tail[4] = {0U, PBL_NET__IP_PROTO_UDP};
  uint32_t sum;

  pbl_put_be16((uint16_t)len, &tail[2]);
  sum = pbl_net__cksum_add(0U, &ip[12], 8U);
  sum = pbl_net__cksum_add(sum, tail, sizeof(tail));
  sum = pbl_net__cksum_add(sum, udp, len);

  return pbl_net__cksum_finish(sum);
}

static void prv_fix_checksums(uint8_t *f, size_t len) {
  uint16_t type;

  if (len < ETH_HDR_LEN) {
    return;
  }

  type = pbl_get_be16(&f[12]);
  f += ETH_HDR_LEN;
  len -= ETH_HDR_LEN;

  if (type == PBL_NET__ETHERTYPE_IPV4 && len >= PBL_NET__IPV4_HDR_LEN) {
    size_t hl = (size_t)(f[0] & 0x0FU) * 4U;
    size_t total = len;

    if (hl < PBL_NET__IPV4_HDR_LEN || hl > len) {
      return;
    }
    pbl_put_be16((uint16_t)total, &f[2]);
    pbl_put_be16(0U, &f[10]);
    pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, f, hl)), &f[10]);

    if ((f[9] == PBL_NET__IP_PROTO_ICMP || f[9] == PBL_NET__IP_PROTO_IGMP) && total >= hl + 4U) {
      pbl_put_be16(0U, &f[hl + 2U]);
      pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &f[hl], total - hl)), &f[hl + 2U]);
    } else if (f[9] == PBL_NET__IP_PROTO_TCP && total >= hl + 20U) {
      struct pbl_net_ipv4_addr src, dst;

      memcpy(src.b, &f[12], 4U);
      memcpy(dst.b, &f[16], 4U);
      pbl_put_be16(0U, &f[hl + 16U]);
      pbl_put_be16(pbl_net__ipv4_cksum(&src, &dst, PBL_NET__IP_PROTO_TCP, &f[hl], total - hl),
                   &f[hl + 16U]);
    } else if (f[9] == PBL_NET__IP_PROTO_UDP && total >= hl + PBL_NET__UDP_HDR_LEN) {
      pbl_put_be16((uint16_t)(total - hl), &f[hl + 4U]);
      pbl_put_be16(0U, &f[hl + 6U]);
      pbl_put_be16(prv_udp4_cksum(f, &f[hl], total - hl), &f[hl + 6U]);
    }
  } else if (type == PBL_NET__ETHERTYPE_IPV6 && len >= PBL_NET__IPV6_HDR_LEN) {
    size_t total = len;
    size_t off;
    uint8_t proto;

    pbl_put_be16((uint16_t)(total - PBL_NET__IPV6_HDR_LEN), &f[4]);
    if (!prv_ipv6_upper(f, total, &off, &proto)) {
      return;
    }
    if (proto == PBL_NET__IP_PROTO_ICMPV6 && off + 4U <= total) {
      pbl_put_be16(0U, &f[off + 2U]);
      pbl_put_be16(prv_ipv6_cksum(f, proto, &f[off], total - off), &f[off + 2U]);
    } else if (proto == PBL_NET__IP_PROTO_TCP && off + 20U <= total) {
      pbl_put_be16(0U, &f[off + 16U]);
      pbl_put_be16(prv_ipv6_cksum(f, proto, &f[off], total - off), &f[off + 16U]);
    } else if (proto == PBL_NET__IP_PROTO_UDP && off + PBL_NET__UDP_HDR_LEN <= total) {
      pbl_put_be16((uint16_t)(total - off), &f[off + 4U]);
      pbl_put_be16(0U, &f[off + 6U]);
      pbl_put_be16(prv_ipv6_cksum(f, proto, &f[off], total - off), &f[off + 6U]);
    }
  }
}

// An mDNS message sent: a probe or a response, its records filling it to the end
static void prv_check_mdns(const uint8_t *m, size_t len) {
  size_t off = 12U;
  uint16_t flags;
  size_t n;

  CHECK(len >= 12U);
  flags = pbl_get_be16(&m[2]);
  CHECK(flags == 0U || flags == 0x8400U);
  n = (size_t)pbl_get_be16(&m[4]);
  for (size_t i = 0U; i < n + pbl_get_be16(&m[6]) + pbl_get_be16(&m[8]) + pbl_get_be16(&m[10]);
       i++) {
    // Names are not compressed
    while (off < len && m[off] != 0U) {
      CHECK(m[off] <= 63U);
      off += 1U + m[off];
    }
    off++;
    CHECK(off + 4U <= len);
    if (i < n) {
      off += 4U;
    } else {
      CHECK(off + 10U <= len);
      off += 10U + pbl_get_be16(&m[off + 8U]);
    }
    CHECK(off <= len);
  }
  CHECK(off == len);
}

// A TCP segment sent: well formed, and remembered for the peer to follow
static void prv_check_tcp(const uint8_t *t, size_t len) {
  size_t off = (size_t)(t[12] >> 4) * 4U;
  uint8_t flags = t[13];

  CHECK(len >= 20U && off >= 20U && off <= len);
  CHECK(pbl_get_be16(&t[0]) != 0U && pbl_get_be16(&t[2]) != 0U);
  CHECK((flags & 0x02U) == 0U || (flags & 0x05U) == 0U);

  s_have_last = true;
  s_last_seq = pbl_get_be32(&t[4]);
  s_last_next = s_last_seq + (uint32_t)(len - off) + ((flags & 0x03U) != 0U ? 1U : 0U);
  s_last_ack = pbl_get_be32(&t[8]);
}

// What the stack sends must be well formed, its checksums right or left to the controller
static void prv_check_tx(const struct pbl_net__if *nif, const uint8_t *f, size_t len,
                         bool offloaded) {
  uint16_t type;

  CHECK(len >= ETH_HDR_LEN && len <= ETH_HDR_LEN + PBL_NET__MTU);
  CHECK(memcmp(&f[6], nif->mac, PBL_NET__MAC_LEN) == 0);

  type = pbl_get_be16(&f[12]);
  f += ETH_HDR_LEN;
  len -= ETH_HDR_LEN;

  if (type == PBL_NET__ETHERTYPE_ARP) {
    CHECK(!offloaded);
    CHECK(len >= 28U);
  } else if (type == PBL_NET__ETHERTYPE_IPV4) {
    size_t hl;

    CHECK(len >= PBL_NET__IPV4_HDR_LEN && (f[0] >> 4) == 4U);
    hl = (size_t)(f[0] & 0x0FU) * 4U;
    // Options only on IGMP, a router alert
    CHECK(hl == PBL_NET__IPV4_HDR_LEN ||
          (hl == PBL_NET__IPV4_HDR_LEN + 4U && f[9] == PBL_NET__IP_PROTO_IGMP &&
           memcmp(&f[20], (const uint8_t[4]){0x94, 4, 0, 0}, 4U) == 0));
    CHECK(len >= hl && pbl_get_be16(&f[2]) == len);
    CHECK((f[12] & 0xF0U) != 0xE0U);
    if (offloaded && hl == PBL_NET__IPV4_HDR_LEN) {
      CHECK(pbl_get_be16(&f[10]) == 0U);
    } else {
      CHECK(pbl_net__cksum_finish(pbl_net__cksum_add(0U, f, hl)) == 0U);
    }
    // To groups: on the link, to their MAC address; mDNS with a TTL of 255
    if ((f[16] & 0xF0U) == 0xE0U) {
      CHECK(f[8] == 1U ||
            (f[8] == 255U && f[9] == PBL_NET__IP_PROTO_UDP && pbl_get_be16(&f[hl]) == 5353U));
      CHECK(memcmp(f - ETH_HDR_LEN,
                   (const uint8_t[6]){0x01, 0x00, 0x5E, f[17] & 0x7FU, f[18], f[19]}, 6U) == 0);
    }
    if (f[9] == PBL_NET__IP_PROTO_IGMP) {
      CHECK((f[16] & 0xF0U) == 0xE0U && len >= hl + 8U);
      CHECK(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &f[hl], len - hl)) == 0U);
    } else if (f[9] == PBL_NET__IP_PROTO_TCP) {
      const uint8_t *t = &f[PBL_NET__IPV4_HDR_LEN];
      struct pbl_net_ipv4_addr src, dst;

      memcpy(src.b, &f[12], 4U);
      memcpy(dst.b, &f[16], 4U);
      prv_check_tcp(t, len - PBL_NET__IPV4_HDR_LEN);
      if (offloaded) {
        CHECK(pbl_get_be16(&t[16]) == 0U);
      } else {
        CHECK(pbl_net__ipv4_cksum(&src, &dst, PBL_NET__IP_PROTO_TCP, t,
                                  len - PBL_NET__IPV4_HDR_LEN) == 0U);
      }
    } else if (f[9] == PBL_NET__IP_PROTO_UDP) {
      const uint8_t *udp = &f[PBL_NET__IPV4_HDR_LEN];

      if (len >= PBL_NET__IPV4_HDR_LEN + PBL_NET__UDP_HDR_LEN + 8U &&
          pbl_get_be16(&udp[0]) == 68U) {
        s_have_dhcp = true;
        s_dhcp_xid = pbl_get_be32(&udp[PBL_NET__UDP_HDR_LEN + 4U]);
      }

      CHECK(len >= PBL_NET__IPV4_HDR_LEN + PBL_NET__UDP_HDR_LEN);
      CHECK(pbl_get_be16(&udp[4]) == len - PBL_NET__IPV4_HDR_LEN);
      if (pbl_get_be16(&udp[0]) == 5353U) {
        prv_check_mdns(&udp[PBL_NET__UDP_HDR_LEN],
                       len - PBL_NET__IPV4_HDR_LEN - PBL_NET__UDP_HDR_LEN);
      }
      if (offloaded) {
        CHECK(pbl_get_be16(&udp[6]) == 0U);
      } else {
        CHECK(pbl_get_be16(&udp[6]) != 0U);
        CHECK(prv_udp4_cksum(f, udp, len - PBL_NET__IPV4_HDR_LEN) == 0U);
      }
    } else if (f[9] == PBL_NET__IP_PROTO_ICMP) {
      CHECK(len >= PBL_NET__IPV4_HDR_LEN + 8U);
      if (offloaded) {
        CHECK(pbl_get_be16(&f[PBL_NET__IPV4_HDR_LEN + 2U]) == 0U);
      } else {
        CHECK(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &f[PBL_NET__IPV4_HDR_LEN],
                                                       len - PBL_NET__IPV4_HDR_LEN)) == 0U);
      }
    }
  } else if (type == PBL_NET__ETHERTYPE_IPV6) {
    size_t off;
    uint8_t proto;

    CHECK(len >= PBL_NET__IPV6_HDR_LEN && (f[0] >> 4) == 6U);
    CHECK(PBL_NET__IPV6_HDR_LEN + pbl_get_be16(&f[4]) == len);
    CHECK(f[8] != 0xFFU);
    CHECK(prv_ipv6_upper(f, len, &off, &proto));
    CHECK(proto == PBL_NET__IP_PROTO_ICMPV6 || proto == PBL_NET__IP_PROTO_UDP ||
          proto == PBL_NET__IP_PROTO_TCP);
    size_t sum_off = proto == PBL_NET__IP_PROTO_UDP   ? 6U
                     : proto == PBL_NET__IP_PROTO_TCP ? 16U
                                                      : 2U;
    CHECK(off + sum_off + 2U <= len);
    if (proto == PBL_NET__IP_PROTO_UDP) {
      CHECK(pbl_get_be16(&f[off + 4U]) == len - off);
      if (pbl_get_be16(&f[off]) == 5353U) {
        prv_check_mdns(&f[off + 8U], len - off - 8U);
      }
    } else if (proto == PBL_NET__IP_PROTO_TCP) {
      prv_check_tcp(&f[off], len - off);
    }
    if (offloaded) {
      CHECK(off == PBL_NET__IPV6_HDR_LEN);
      CHECK(pbl_get_be16(&f[off + sum_off]) == 0U);
    } else {
      CHECK(proto != PBL_NET__IP_PROTO_UDP || pbl_get_be16(&f[off + sum_off]) != 0U);
      CHECK(prv_ipv6_cksum(f, proto, &f[off], len - off) == 0U);
    }
  } else {
    CHECK(false);
  }
}

static int prv_send(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  prv_check_tx(nif, pbl_net__buf_data(b), b->len, (b->flags & PBL_NET__BUF_TX_CSUM) != 0U);
  pbl_net__buf_free(b);

  return 0;
}

static void prv_set_filter(struct pbl_net__if *nif, const uint8_t (*mcast)[PBL_NET__MAC_LEN],
                           size_t num_mcast) {
  CHECK(num_mcast <= 2U + CONFIG_NET_IPV6_ADDRS + CONFIG_NET_MCAST_GROUPS);
  for (size_t i = 0U; i < num_mcast; i++) {
    CHECK((mcast[i][0] & 0x01U) != 0U);
  }
}

static const struct pbl_net__if_ops s_ops = {
  .send = prv_send,
  .set_filter = prv_set_filter,
};

static void prv_tick(uint32_t ms) {
  s_now_ms += ms;
  PBL_NET__IF_FOREACH(nif) {
    pbl_net__arp_tick(nif);
    pbl_net__nd_tick(nif);
    pbl_net__mld_tick(nif);
    pbl_net__igmp_tick(nif);
    pbl_net__dhcp_tick(nif);
  }
  (void)pbl_net__mdns_tick();
  (void)pbl_net__tcp_tick();
  pbl_net__tcp_keepalive_tick();
}

// Sets the sequence and acknowledgment numbers of a TCP segment in @p f as the peer of the last
// segment sent would, or the transaction of a DHCP reply as the server of the last request
static void prv_follow(uint8_t *f, size_t len) {
  size_t off;
  uint8_t proto;

  if (len < ETH_HDR_LEN) {
    return;
  }

  f += ETH_HDR_LEN;
  len -= ETH_HDR_LEN;

  if (pbl_get_be16(&f[-2]) == PBL_NET__ETHERTYPE_IPV4 && len >= PBL_NET__IPV4_HDR_LEN) {
    off = (size_t)(f[0] & 0x0FU) * 4U;
    proto = f[9];
  } else if (pbl_get_be16(&f[-2]) == PBL_NET__ETHERTYPE_IPV6 && len >= PBL_NET__IPV6_HDR_LEN) {
    if (!prv_ipv6_upper(f, len, &off, &proto)) {
      return;
    }
  } else {
    return;
  }

  // A DHCP reply takes the transaction and hardware address of the last request
  if (proto == PBL_NET__IP_PROTO_UDP && s_have_dhcp && off + PBL_NET__UDP_HDR_LEN + 34U <= len &&
      pbl_get_be16(&f[off + 2U]) == 68U) {
    pbl_put_be32(s_dhcp_xid, &f[off + PBL_NET__UDP_HDR_LEN + 4U]);
    memcpy(&f[off + PBL_NET__UDP_HDR_LEN + 28U], s_our_mac, PBL_NET__MAC_LEN);
    return;
  }

  if (proto != PBL_NET__IP_PROTO_TCP || off + 20U > len) {
    return;
  }

  if (!s_have_last) {
    return;
  }

  pbl_put_be32(s_last_ack, &f[off + 4U]);
  pbl_put_be32(s_last_next, &f[off + 8U]);
}

static void prv_rx(struct pbl_net__if *nif, const uint8_t *data, size_t len, uint8_t op) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U);
  uint8_t *p;

  if (b == nullptr) {
    return;
  }

  p = pbl_net__buf_put(b, len);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return;
  }

  memcpy(p, data, len);
  if (op == OP_TCP_FRAME) {
    prv_follow(p, len);
  }
  if (op != OP_FRAME) {
    prv_fix_checksums(p, len);
  }

  pbl_net__eth_input(nif, b);
}

static void prv_echo(void) {
  static uint8_t buf[PBL_NET__MTU];
  struct pbl_net_sockaddr from;
  int len;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_echo); i++) {
    while ((len = pbl_net_recvfrom(s_echo[i], buf, sizeof(buf), &from, PBL_NO_WAIT)) >= 0) {
      CHECK((size_t)len <= sizeof(buf));
      (void)pbl_net_sendto(s_echo[i], buf, (size_t)len, &from);
    }
    CHECK(len == -EAGAIN);
  }
}

static void prv_tcp_echo(void) {
  static uint8_t buf[512];
  int s, len;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_listen); i++) {
    while (s_num_streams < PBL_ARRAY_SIZE(s_streams) &&
           (s = pbl_net_accept(s_listen[i], nullptr, PBL_NO_WAIT)) >= 0) {
      s_streams[s_num_streams++] = s;
    }
  }

  for (size_t i = 0U; i < s_num_streams;) {
    while ((len = pbl_net_recv(s_streams[i], buf, sizeof(buf), PBL_NO_WAIT)) > 0) {
      (void)pbl_net_send(s_streams[i], buf, (size_t)len, PBL_NO_WAIT);
    }
    if (len != -EAGAIN) {
      CHECK(pbl_net_close(s_streams[i]) == 0);
      s_streams[i] = s_streams[--s_num_streams];
    } else {
      i++;
    }
  }
}

static const char *const s_txt[] = {"path=/"};
static const struct pbl_net_mdns_service s_http = {
  .instance = "My Device",
  .type = "_http._tcp",
  .port = 80U,
  .txt = s_txt,
  .n_txt = 1U,
};

static void prv_setup(uint8_t cfg) {
  s_now_ms = 1000U;
  s_rng = 0x12345678U;

  CHECK(pbl_net__random_init() == 0);
  pbl_net__buf_init();
  pbl_net__if_reset();
  (void)pbl_net__if_add(&s_ops, nullptr, s_our_mac, PBL_NET__MTU);
  s_nif.link_up = true;
  s_nif.tx_csum = (cfg & CFG_TX_CSUM) != 0U;
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = (struct pbl_net_ipv4_addr){{192, 0, 2, 2}};
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
  s_nif.ipv4_gw = (struct pbl_net_ipv4_addr){{192, 0, 2, 1}};

  (void)pbl_net__if_add(&s_ops, nullptr, s_mac2, PBL_NET__MTU);
  s_nif2.link_up = true;
  s_nif2.tx_csum = s_nif.tx_csum;
  s_nif2.ipv4_set = true;
  s_nif2.ipv4_addr = (struct pbl_net_ipv4_addr){{198, 51, 100, 2}};
  s_nif2.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};

  pbl_net__arp_reset(&s_nif);
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_net__ipv6_link_up(&s_nif);
  pbl_net__ipv6_link_up(&s_nif2);

  s_echo[0] = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  s_echo[1] = pbl_net_socket(PBL_NET_IPV6, PBL_NET_DGRAM);
  CHECK(pbl_net_bind(s_echo[0],
                     &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = ECHO_PORT}) == 0);
  CHECK(pbl_net_bind(s_echo[1],
                     &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .port = ECHO_PORT}) == 0);
  CHECK(pbl_net_join(
            s_echo[0],
            &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .ipv4 = {{224, 0, 0, 251}}}) == 0);
  CHECK(
      pbl_net_join(s_echo[1], &(struct pbl_net_sockaddr){
                                .family = PBL_NET_IPV6,
                                .ipv6 = {{0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFB}}
                              }) == 0);

  s_listen[0] = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  s_listen[1] = pbl_net_socket(PBL_NET_IPV6, PBL_NET_STREAM);
  CHECK(pbl_net_bind(s_listen[0],
                     &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = TCP_PORT}) == 0);
  CHECK(pbl_net_bind(s_listen[1],
                     &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .port = TCP_PORT}) == 0);
  CHECK(pbl_net_listen(s_listen[0], 2) == 0);
  CHECK(pbl_net_listen(s_listen[1], 2) == 0);
  s_num_streams = 0U;
  s_have_last = false;
  s_have_dhcp = false;
  pbl_net__dhcp_reset(&s_nif);
  pbl_net__dhcp_reset(&s_nif2);
  pbl_net__dns_reset();

  // The responder, with a service, probed and announced over IPv4
  pbl_net__mdns_reset();
  CHECK(pbl_net_mdns_start(1, "pebble") == 0);
  CHECK(pbl_net_mdns_add_service(&s_http) == 0);
  for (int i = 0; i < 12; i++) {
    prv_tick(250U);
  }

  if ((cfg & CFG_DHCP) != 0U) {
    s_nif.ipv4_set = false;
    pbl_net__dhcp_start(&s_nif);
  }

  // Past the duplicate address check, or left in it for the input to disturb
  if ((cfg & CFG_LL_READY) != 0U) {
    prv_tick(0U);
    prv_tick(1000U);
  }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  size_t i = 1U;

  if (size < 1U) {
    return 0;
  }

  prv_setup(data[0]);

  while (i < size) {
    struct pbl_net__if *nif = (data[i] & OP_SECOND_IF) != 0U ? &s_nif2 : &s_nif;
    uint8_t op = (data[i++] & ~OP_SECOND_IF) % OP_COUNT;

    if (op == OP_TIME) {
      if (i < size) {
        prv_tick((uint32_t)data[i++] * 20U);
      }
      continue;
    }

    if (i + 2U > size) {
      break;
    }

    size_t len = pbl_get_be16(&data[i]);
    i += 2U;
    if (len > size - i) {
      len = size - i;
    }
    if (len > ETH_HDR_LEN + PBL_NET__MTU) {
      len = ETH_HDR_LEN + PBL_NET__MTU;
    }

    prv_rx(nif, &data[i], len, op);
    prv_echo();
    prv_tcp_echo();
    i += len;
  }

  // Whatever waits for an address is dropped with it; every buffer is back then
  PBL_NET__IF_FOREACH(nif) {
    pbl_net__arp_reset(nif);
    pbl_net__ipv6_link_up(nif);
  }
  CHECK(pbl_net__buf_available(PBL_NET__BUF_RX) == CONFIG_NET_BUF_RX_COUNT);
  CHECK(pbl_net__buf_available(PBL_NET__BUF_TX) == CONFIG_NET_BUF_TX_COUNT);

  return 0;
}
