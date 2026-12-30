/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "buf.h"
#include "net_private.h"
#include "random.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/drivers/rng.h>
#include <pbl/drivers/uart.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/time.h>
#include <pbl/net/ppp.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

// The PPP link, fed what its port receives and the passing of time by the fuzzer, with a
// deterministic clock and random numbers. Every frame the link sends is checked, and every buffer
// must come back once the link is stopped.
//
// The input is a configuration byte, then operations, each an opcode byte and its operand:
//   bytes:  a length byte and bytes, received as they are
//   frame:  a length byte, then a protocol and its information, framed first, so that mutations
//           get past the framing
//   time:   a byte, times 100 ms to let pass before the timers run
//   reply:  a byte for the control protocol, a code, a length byte and data: a packet with the
//           identifier of the last request the link sent for the protocol, as its peer would
//           answer, with the options of that request instead of the data if the code has its top
//           bit set

#define OP_BYTES 0U
#define OP_FRAME 1U
#define OP_TIME  2U
#define OP_REPLY 3U
#define OP_COUNT 4U

#define CFG_CREDENTIALS 0x01U
// The port takes a few bytes at a time
#define CFG_SLOW_PORT 0x04U

#define REPLY_OWN_OPTIONS 0x80U

#define FLAG      0x7EU
#define ESCAPE    0x7DU
#define FCS_GOOD  0xF0B8U
#define CODE_REQ  1U
#define SLOW_ROOM 48U

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
      abort();                                                                 \
    }                                                                          \
  } while (0)

static const uint16_t s_protos[] = {0xC021U, 0x8021U, 0x8057U, 0xC023U};

struct request {
  bool sent;
  uint8_t id;
  uint8_t opts[64];
  size_t len;
};

static const struct pbl_uart *const s_uart = (const struct pbl_uart *)0x1000;
static struct pbl_net__if *s_nif;
static uint64_t s_now_ms;
static uint32_t s_rng;
static uint8_t s_cfg;
static pbl_uart_rx_callback_t s_rx_cb;
static size_t s_room;
static struct request s_requests[PBL_ARRAY_SIZE(s_protos)];

// The frame the link is sending, unescaped
static uint8_t s_tx[CONFIG_NET_BUF_SIZE + 64U];
static size_t s_tx_len;
static bool s_tx_escape;

[[noreturn]] void pbl_panic_bare_at(const char *filename, int line) {
  abort();
}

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

void pbl_net__ppp_kick(void) {
}

void pbl_net__mdns_kick(void) {
}

void pbl_net__event(struct pbl_net__if *nif, uint32_t events) {
}

uint64_t pbl_net__now_ms(void) {
  return s_now_ms;
}

void *pbl_calloc(size_t n, size_t size) {
  return calloc(n, size);
}

void pbl_free(void *p) {
  free(p);
}

const struct pbl_rng *const RNG = nullptr;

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

static uint16_t prv_fcs(const uint8_t *data, size_t len) {
  uint16_t fcs = 0xFFFFU;

  for (size_t i = 0U; i < len; i++) {
    fcs ^= data[i];
    for (int bit = 0; bit < 8; bit++) {
      fcs = (fcs & 1U) != 0U ? (uint16_t)((fcs >> 1) ^ 0x8408U) : (uint16_t)(fcs >> 1);
    }
  }

  return fcs;
}

// A frame the link sent: whole, and its request kept for the replies to follow
static void prv_sent(void) {
  uint16_t proto;

  CHECK(s_tx_len >= 6U);
  CHECK(prv_fcs(s_tx, s_tx_len) == FCS_GOOD);
  CHECK(s_tx[0] == 0xFFU && s_tx[1] == 0x03U);
  proto = pbl_get_be16(&s_tx[2]);

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_protos); i++) {
    struct request *req = &s_requests[i];
    size_t len = s_tx_len - 6U;

    if (proto != s_protos[i]) {
      continue;
    }
    // A control packet says its own length
    CHECK(len >= 4U && pbl_get_be16(&s_tx[6]) == len);
    if (s_tx[4] == CODE_REQ) {
      req->sent = true;
      req->id = s_tx[5];
      req->len = len - 4U < sizeof(req->opts) ? len - 4U : sizeof(req->opts);
      memcpy(req->opts, &s_tx[8], req->len);
    }
  }
}

int pbl_uart_rx_enable(const struct pbl_uart *uart, pbl_uart_rx_callback_t cb, void *arg) {
  s_rx_cb = cb;
  return 0;
}

int pbl_uart_rx_disable(const struct pbl_uart *uart) {
  s_rx_cb = nullptr;
  return 0;
}

int pbl_uart_write(const struct pbl_uart *uart, const void *data, size_t len,
                   pbl_timeout_t timeout) {
  const uint8_t *p = data;
  size_t n = len < s_room ? len : s_room;

  for (size_t i = 0U; i < n; i++) {
    uint8_t c = p[i];

    if (c == FLAG) {
      CHECK(!s_tx_escape);
      if (s_tx_len != 0U) {
        prv_sent();
      }
      s_tx_len = 0U;
    } else if (c == ESCAPE) {
      CHECK(!s_tx_escape);
      s_tx_escape = true;
    } else {
      CHECK(s_tx_len < sizeof(s_tx));
      s_tx[s_tx_len++] = s_tx_escape ? c ^ 0x20U : c;
      s_tx_escape = false;
    }
  }
  s_room -= n;

  return n != 0U ? (int)n : -ETIMEDOUT;
}

static void prv_poll(void) {
  s_room = (s_cfg & CFG_SLOW_PORT) != 0U ? SLOW_ROOM : SIZE_MAX;
  (void)pbl_net__ppp_poll();
  pbl_net__nd_tick(s_nif);
}

static void prv_rx(const uint8_t *p, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    if (s_rx_cb == nullptr) {
      prv_poll();
      CHECK(s_rx_cb != nullptr);
    }
    s_rx_cb(s_uart, p[i], nullptr);
  }
  prv_poll();
}

static void prv_rx_frame(uint16_t proto, const uint8_t *info, size_t len) {
  uint8_t raw[4U + 255U + 4U + sizeof(((struct request *)0)->opts) + 2U] = {0xFF, 0x03};
  uint8_t out[2U * sizeof(raw) + 2U];
  size_t n = 0U;

  pbl_put_be16(proto, &raw[2]);
  memcpy(&raw[4], info, len);
  pbl_put_le16((uint16_t)~prv_fcs(raw, 4U + len), &raw[4U + len]);

  out[n++] = FLAG;
  for (size_t i = 0U; i < 6U + len; i++) {
    if (raw[i] == FLAG || raw[i] == ESCAPE || raw[i] < 0x20U) {
      out[n++] = ESCAPE;
      out[n++] = raw[i] ^ 0x20U;
    } else {
      out[n++] = raw[i];
    }
  }
  out[n++] = FLAG;
  prv_rx(out, n);
}

static void prv_reply(uint8_t which, uint8_t code, const uint8_t *data, size_t len) {
  const struct request *req = &s_requests[which % PBL_ARRAY_SIZE(s_protos)];
  uint8_t pkt[4U + 255U + sizeof(req->opts)] = {code & (uint8_t)~REPLY_OWN_OPTIONS, req->id};
  size_t n = 4U;

  if (!req->sent) {
    return;
  }
  if ((code & REPLY_OWN_OPTIONS) != 0U) {
    memcpy(&pkt[n], req->opts, req->len);
    n += req->len;
  } else {
    memcpy(&pkt[n], data, len);
    n += len;
  }
  pbl_put_be16((uint16_t)n, &pkt[2]);
  prv_rx_frame(s_protos[which % PBL_ARRAY_SIZE(s_protos)], pkt, n);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static struct pbl_net_ppp_config cfg;
  size_t pos = 1U;

  if (size < 1U) {
    return 0;
  }

  s_cfg = data[0];
  s_now_ms = 1000U;
  s_rng = 0x12345678U;
  s_tx_len = 0U;
  s_tx_escape = false;
  s_rx_cb = nullptr;
  s_room = SIZE_MAX;
  memset(s_requests, 0, sizeof(s_requests));

  CHECK(pbl_net__random_init() == 0);
  pbl_net__buf_init();
  pbl_net__if_reset();
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_net__dns_reset();
  s_nif = pbl_net__ppp_add();
  CHECK(s_nif != nullptr);

  cfg = (struct pbl_net_ppp_config){.uart = s_uart};
  if ((s_cfg & CFG_CREDENTIALS) != 0U) {
    cfg.user = "user";
    cfg.password = "password";
  }
  CHECK(pbl_net_ppp_start(&cfg) == 0);
  prv_poll();

  while (pos < size) {
    uint8_t op = data[pos++] % OP_COUNT;
    size_t len;

    if (pos == size) {
      break;
    }
    if (op == OP_TIME) {
      s_now_ms += (uint64_t)data[pos++] * 100U;
      prv_poll();
      continue;
    }
    if (op == OP_REPLY) {
      if (size - pos < 3U || size - pos - 3U < data[pos + 2U]) {
        break;
      }
      prv_reply(data[pos], data[pos + 1U], &data[pos + 3U], data[pos + 2U]);
      pos += 3U + data[pos + 2U];
      continue;
    }

    len = data[pos++];
    if (len > size - pos) {
      break;
    }
    if (op == OP_FRAME) {
      if (len >= 2U) {
        prv_rx_frame(pbl_get_be16(&data[pos]), &data[pos + 2U], len - 2U);
      }
    } else {
      prv_rx(&data[pos], len);
    }
    pos += len;
  }

  CHECK(pbl_net_ppp_stop() == 0);
  CHECK(!s_nif->link_up && !s_nif->ipv4_set);
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  CHECK(pbl_net__buf_available(PBL_NET__BUF_RX) == CONFIG_NET_BUF_RX_COUNT);
  CHECK(pbl_net__buf_available(PBL_NET__BUF_TX) == CONFIG_NET_BUF_TX_COUNT);

  return 0;
}
