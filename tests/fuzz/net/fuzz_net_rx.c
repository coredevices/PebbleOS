/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "buf.h"
#include "cksum.h"
#include "net_private.h"
#include "random.h"
#include "rd.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/drivers/rng.h>
#include <pbl/util/byteorder.h>

// The receive path of the stack, fed frames and the passing of time by the fuzzer, with a
// deterministic clock and random numbers. Every frame the stack sends is checked, and every
// buffer must come back once its state is reset.
//
// The input is a configuration byte, then operations, each an opcode byte and its operand:
//   frame:        a 16-bit length and the frame, injected as it is
//   fixed frame:  the same, with its IP length and its IPv4, ICMP and ICMPv6 checksums made right
//                 first, so that mutations get past them
//   time:         a byte, times 20 ms to let pass before the timers run

#define OP_FRAME       0U
#define OP_FIXED_FRAME 1U
#define OP_TIME        2U
#define OP_COUNT       3U

#define CFG_TX_CSUM  0x01U
#define CFG_LL_READY 0x02U

#define ETH_HDR_LEN   14U
#define MAX_EXT_HDRS  4U
#define PROTO_DSTOPTS 60U
#define PROTO_ROUTING 43U

#define CHECK(cond) \
  do {              \
    if (!(cond)) {  \
      abort();      \
    }               \
  } while (0)

static struct pbl_net__if s_nif;
static uint64_t s_now_ms;
static uint32_t s_rng;

static const uint8_t s_our_mac[PBL_NET__MAC_LEN] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};

// A failed assertion in the stack is a finding
[[noreturn]] void pbl_panic_bare_at(const char *filename, int line) {
  abort();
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

static uint16_t prv_ipv6_cksum(const uint8_t *ip, const uint8_t *data, size_t len) {
  struct pbl_net_ipv6_addr src, dst;

  memcpy(src.b, &ip[8], sizeof(src.b));
  memcpy(dst.b, &ip[24], sizeof(dst.b));

  return pbl_net__ipv6_cksum(&src, &dst, PBL_NET__IP_PROTO_ICMPV6, data, len);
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

    if (f[9] == PBL_NET__IP_PROTO_ICMP && total >= hl + 4U) {
      pbl_put_be16(0U, &f[hl + 2U]);
      pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, &f[hl], total - hl)), &f[hl + 2U]);
    }
  } else if (type == PBL_NET__ETHERTYPE_IPV6 && len >= PBL_NET__IPV6_HDR_LEN) {
    size_t total = len;
    size_t off;
    uint8_t proto;

    pbl_put_be16((uint16_t)(total - PBL_NET__IPV6_HDR_LEN), &f[4]);
    if (!prv_ipv6_upper(f, total, &off, &proto) || proto != PBL_NET__IP_PROTO_ICMPV6 ||
        off + 4U > total) {
      return;
    }
    pbl_put_be16(0U, &f[off + 2U]);
    pbl_put_be16(prv_ipv6_cksum(f, &f[off], total - off), &f[off + 2U]);
  }
}

// What the stack sends must be well formed, its checksums right or left to the controller
static void prv_check_tx(const uint8_t *f, size_t len, bool offloaded) {
  uint16_t type;

  CHECK(len >= ETH_HDR_LEN && len <= ETH_HDR_LEN + PBL_NET__MTU);
  CHECK(memcmp(&f[6], s_our_mac, PBL_NET__MAC_LEN) == 0);

  type = pbl_get_be16(&f[12]);
  f += ETH_HDR_LEN;
  len -= ETH_HDR_LEN;

  if (type == PBL_NET__ETHERTYPE_ARP) {
    CHECK(!offloaded);
    CHECK(len >= 28U);
  } else if (type == PBL_NET__ETHERTYPE_IPV4) {
    CHECK(len >= PBL_NET__IPV4_HDR_LEN && f[0] == 0x45U);
    CHECK(pbl_get_be16(&f[2]) == len);
    CHECK((f[12] & 0xF0U) != 0xE0U);
    if (offloaded) {
      CHECK(pbl_get_be16(&f[10]) == 0U);
    } else {
      CHECK(pbl_net__cksum_finish(pbl_net__cksum_add(0U, f, PBL_NET__IPV4_HDR_LEN)) == 0U);
    }
    if (f[9] == PBL_NET__IP_PROTO_ICMP) {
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
    CHECK(prv_ipv6_upper(f, len, &off, &proto) && proto == PBL_NET__IP_PROTO_ICMPV6);
    CHECK(off + 4U <= len);
    if (offloaded) {
      CHECK(off == PBL_NET__IPV6_HDR_LEN);
      CHECK(pbl_get_be16(&f[off + 2U]) == 0U);
    } else {
      CHECK(prv_ipv6_cksum(f, &f[off], len - off) == 0U);
    }
  } else {
    CHECK(false);
  }
}

static int prv_send(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  prv_check_tx(pbl_net__buf_data(b), b->len, (b->flags & PBL_NET__BUF_TX_CSUM) != 0U);
  pbl_net__buf_free(b);

  return 0;
}

static void prv_set_filter(struct pbl_net__if *nif, const uint8_t (*mcast)[PBL_NET__MAC_LEN],
                           size_t num_mcast) {
  CHECK(num_mcast <= CONFIG_NET_IPV6_ADDRS + 1U);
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
  pbl_net__arp_tick(&s_nif);
  pbl_net__nd_tick(&s_nif);
  pbl_net__mld_tick(&s_nif);
}

static void prv_rx(const uint8_t *data, size_t len, bool fix) {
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
  if (fix) {
    prv_fix_checksums(p, len);
  }

  pbl_net__eth_input(&s_nif, b);
}

static void prv_setup(uint8_t cfg) {
  s_now_ms = 1000U;
  s_rng = 0x12345678U;

  CHECK(pbl_net__random_init() == 0);
  pbl_net__buf_init();
  pbl_net__if_init(&s_nif, &s_ops, nullptr, s_our_mac, PBL_NET__MTU);
  s_nif.link_up = true;
  s_nif.tx_csum = (cfg & CFG_TX_CSUM) != 0U;
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = (struct pbl_net_ipv4_addr){{192, 0, 2, 2}};
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
  s_nif.ipv4_gw = (struct pbl_net_ipv4_addr){{192, 0, 2, 1}};

  pbl_net__arp_reset();
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__ipv6_link_up(&s_nif);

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
    uint8_t op = data[i++] % OP_COUNT;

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

    prv_rx(&data[i], len, op == OP_FIXED_FRAME);
    i += len;
  }

  // Whatever waits for an address is dropped with it; every buffer is back then
  pbl_net__arp_reset();
  pbl_net__ipv6_link_up(&s_nif);
  CHECK(pbl_net__buf_available(PBL_NET__BUF_RX) == CONFIG_NET_BUF_RX_COUNT);
  CHECK(pbl_net__buf_available(PBL_NET__BUF_TX) == CONFIG_NET_BUF_TX_COUNT);

  return 0;
}
