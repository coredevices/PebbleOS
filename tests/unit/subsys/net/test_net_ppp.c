/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/drivers/uart.h>
#include <pbl/net/dns.h>
#include <pbl/net/net.h>
#include <pbl/net/ppp.h>
#include <pbl/net/socket.h>

#define LCP    0xC021U
#define PAP    0xC023U
#define CHAP   0xC223U
#define IPCP   0x8021U
#define IPV6CP 0x8057U
#define IPV4   0x0021U
#define IPV6   0x0057U

#define REQ      1U
#define ACK      2U
#define NAK      3U
#define REJ      4U
#define TERM_REQ 5U
#define TERM_ACK 6U
#define CODE_REJ 7U
#define PROT_REJ 8U
#define ECHO_REQ 9U
#define ECHO_REP 10U

// A frame the stack sent, unescaped and checked, from its protocol on
struct frame {
  uint16_t proto;
  uint8_t data[1600];
  size_t len;
};

static const struct pbl_uart *const s_uart = (const struct pbl_uart *)0x1000;
static struct pbl_net__if *s_ppp;
static pbl_uart_rx_callback_t s_rx_cb;
// What the port was given, and how much of it the test has read
static uint8_t s_wire[16384];
static size_t s_wire_len;
static size_t s_wire_off;
// How many bytes the port takes before it is full
static size_t s_room;

static const struct pbl_net_ipv4_addr s_addr = {{10, 64, 64, 2}};
static const struct pbl_net_ipv4_addr s_peer = {{10, 64, 64, 1}};
static const struct pbl_net_ipv4_addr s_dns1 = {{9, 9, 9, 9}};
static const uint8_t s_peer_iid[8] = {0, 0, 0, 0, 0, 0, 0, 0x11};

int pbl_msgq_put(struct pbl_msgq *q, const void *msg, pbl_timeout_t timeout) {
  return 0;
}

void pbl_net__ppp_kick(void) {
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
  size_t n = len < s_room ? len : s_room;

  pbl_test_assert(s_wire_len + n <= sizeof(s_wire));
  memcpy(&s_wire[s_wire_len], data, n);
  s_wire_len += n;
  s_room -= n;

  return n != 0U ? (int)n : -ETIMEDOUT;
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

static void prv_poll(uint64_t ms) {
  s_now_ms += ms;
  (void)pbl_net__ppp_poll();
  pbl_net__nd_tick(s_ppp);
}

// The next frame the stack sent: false when there is none
static bool prv_next(struct frame *f) {
  uint8_t raw[1700];
  size_t n = 0U;

  (void)pbl_net__ppp_poll();
  while (s_wire_off < s_wire_len && s_wire[s_wire_off] == 0x7EU) {
    s_wire_off++;
  }
  if (s_wire_off == s_wire_len) {
    return false;
  }
  while (s_wire[s_wire_off] != 0x7EU) {
    uint8_t c = s_wire[s_wire_off++];

    pbl_test_assert(s_wire_off < s_wire_len);
    if (c == 0x7DU) {
      c = s_wire[s_wire_off++] ^ 0x20U;
      pbl_test_assert(s_wire_off < s_wire_len);
    }
    pbl_test_assert(n < sizeof(raw));
    raw[n++] = c;
  }

  pbl_test_assert(n >= 6U);
  pbl_test_assert_eq(prv_fcs(raw, n), 0xF0B8U);
  pbl_test_assert_eq(raw[0], 0xFFU);
  pbl_test_assert_eq(raw[1], 0x03U);
  f->proto = pbl_get_be16(&raw[2]);
  f->len = n - 6U;
  memcpy(f->data, &raw[4], f->len);

  return true;
}

// The next frame, which is one of @p proto with @p code
static struct frame prv_expect(uint16_t proto, uint8_t code) {
  struct frame f;

  // What neighbor discovery sends meanwhile is let by
  do {
    pbl_test_assert(prv_next(&f));
  } while (f.proto == IPV6 && proto != IPV6);
  pbl_test_assert_eq(f.proto, proto);
  pbl_test_assert(f.len >= 4U);
  pbl_test_assert_eq(f.data[0], code);
  pbl_test_assert_eq(pbl_get_be16(&f.data[2]), f.len);

  return f;
}

static void prv_none(void) {
  struct frame f;

  while (prv_next(&f)) {
    pbl_test_assert_eq(f.proto, IPV6);
  }
}

// Feeds bytes in as the port's interrupt would, then has the stack take them
static void prv_bytes(const uint8_t *p, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    // Held back while the stack does not take them
    if (s_rx_cb == nullptr) {
      (void)pbl_net__ppp_poll();
    }
    s_rx_cb(s_uart, p[i], nullptr);
  }
  (void)pbl_net__ppp_poll();
}

// Writes the frame of @p proto with @p data to @p out, returning its length
static size_t prv_frame(uint16_t proto, const void *data, size_t len, uint8_t *out) {
  uint8_t raw[1700] = {0xFF, 0x03};
  size_t n = 0U;
  uint16_t fcs;

  pbl_put_be16(proto, &raw[2]);
  memcpy(&raw[4], data, len);
  fcs = (uint16_t)~prv_fcs(raw, 4U + len);
  pbl_put_le16(fcs, &raw[4U + len]);

  out[n++] = 0x7EU;
  for (size_t i = 0U; i < 6U + len; i++) {
    if (raw[i] == 0x7EU || raw[i] == 0x7DU || raw[i] < 0x20U) {
      out[n++] = 0x7DU;
      out[n++] = raw[i] ^ 0x20U;
    } else {
      out[n++] = raw[i];
    }
  }
  out[n++] = 0x7EU;

  return n;
}

static void prv_rx_frame(uint16_t proto, const void *data, size_t len) {
  uint8_t out[3500];

  prv_bytes(out, prv_frame(proto, data, len, out));
}

static void prv_rx_cp(uint16_t proto, uint8_t code, uint8_t id, const void *data, size_t len) {
  uint8_t p[256] = {code, id};

  pbl_put_be16((uint16_t)(4U + len), &p[2]);
  if (len != 0U) {
    memcpy(&p[4], data, len);
  }
  prv_rx_frame(proto, p, 4U + len);
}

// Acknowledges the request the stack sent
static void prv_ack(const struct frame *req) {
  prv_rx_cp(req->proto, ACK, req->data[1], &req->data[4], req->len - 4U);
}

// LCP opened by both sides, the peer asking for PAP if @p pap
static void prv_lcp_up(bool pap) {
  static const uint8_t opts[] = {2, 6, 0, 0, 0, 0, 5, 6, 0x11, 0x22, 0x33, 0x44, 3, 4, 0xC0, 0x23};
  struct frame req = prv_expect(LCP, REQ);

  prv_rx_cp(LCP, REQ, 1U, opts, pap ? sizeof(opts) : sizeof(opts) - 4U);
  pbl_test_assert_eq(prv_expect(LCP, ACK).data[1], 1U);
  prv_ack(&req);
}

// IPCP and IPV6CP opened: the peer gives the address and one DNS server
static void prv_network_up(void) {
  uint8_t opts[18];
  struct frame ipcp = prv_expect(IPCP, REQ);
  struct frame ipv6cp = prv_expect(IPV6CP, REQ);

  // Ours asks for an address and two DNS servers, all unknown
  pbl_test_assert_eq(ipcp.len, 4U + 18U);
  pbl_test_assert_eq(ipcp.data[4], 3U);
  pbl_test_assert_eq(pbl_get_be32(&ipcp.data[6]), 0U);

  // Rejects the second server, gives the rest
  prv_rx_cp(IPCP, REJ, ipcp.data[1], (uint8_t[]){131, 6, 0, 0, 0, 0}, 6U);
  ipcp = prv_expect(IPCP, REQ);
  pbl_test_assert_eq(ipcp.len, 4U + 12U);
  memcpy(opts, (uint8_t[]){3, 6, 10, 64, 64, 2, 129, 6, 9, 9, 9, 9}, 12U);
  prv_rx_cp(IPCP, NAK, ipcp.data[1], opts, 12U);
  ipcp = prv_expect(IPCP, REQ);
  pbl_test_assert(memcmp(&ipcp.data[4], opts, 12U) == 0);
  prv_ack(&ipcp);

  prv_rx_cp(IPCP, REQ, 7U, (uint8_t[]){3, 6, 10, 64, 64, 1}, 6U);
  pbl_test_assert_eq(prv_expect(IPCP, ACK).data[1], 7U);

  opts[0] = 1U;
  opts[1] = 10U;
  memcpy(&opts[2], s_peer_iid, 8U);
  prv_rx_cp(IPV6CP, REQ, 9U, opts, 10U);
  pbl_test_assert_eq(prv_expect(IPV6CP, ACK).data[1], 9U);
  prv_ack(&ipv6cp);
}

static void prv_up(void) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart};

  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);
  prv_lcp_up(false);
  prv_network_up();
}

PBL_TEST_SETUP(net_ppp) {
  net_test_setup();
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_net__dns_reset();
  pbl_test_assert_eq(pbl_net__random_init(), 0);
  s_wire_len = 0U;
  s_wire_off = 0U;
  s_room = SIZE_MAX;
  s_rx_cb = nullptr;
  s_ppp = pbl_net__ppp_add();
  pbl_test_assert(s_ppp != nullptr);
}

PBL_TEST_TEARDOWN(net_ppp) {
  (void)pbl_net_ppp_stop();
  net_test_assert_no_leak();
}

PBL_TEST(net_ppp, establishes) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart};
  struct pbl_net_sockaddr dns[2];
  struct frame f;

  pbl_test_assert_str_eq(s_ppp->name, "ppp0");
  pbl_test_assert(!s_ppp->link_up);
  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);
  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), -EALREADY);

  // Asks for no control character to be escaped, and tells its magic number
  f = prv_expect(LCP, REQ);
  pbl_test_assert_eq(f.len, 4U + 12U);
  pbl_test_assert(memcmp(&f.data[4], (uint8_t[]){2, 6, 0, 0, 0, 0, 5, 6}, 8U) == 0);
  pbl_test_assert(pbl_get_be32(&f.data[12]) != 0U);
  s_wire_off = 0U;

  prv_lcp_up(false);
  pbl_test_assert(s_ppp->link_up);
  prv_network_up();

  pbl_test_assert(s_ppp->ipv4_set);
  pbl_test_assert(memcmp(s_ppp->ipv4_addr.b, s_addr.b, 4) == 0);
  pbl_test_assert(memcmp(s_ppp->ipv4_gw.b, s_peer.b, 4) == 0);
  pbl_test_assert_eq(pbl_net_get_dns(dns, 2U), 1U);
  pbl_test_assert(memcmp(dns[0].ipv4.b, s_dns1.b, 4) == 0);
  pbl_test_assert(pbl_net__ipv4_route(&(struct pbl_net_ipv4_addr){{203, 0, 113, 1}}) == s_ppp);

  // A link-local address of an identifier of its own, checked for duplicates as any
  pbl_test_assert_eq(s_ppp->ipv6_addrs[0].state, PBL_NET__IPV6_ADDR_TENTATIVE);
  pbl_test_assert_eq(s_ppp->ipv6_addrs[0].addr.b[0], 0xFEU);
  pbl_test_assert_eq(s_ppp->ipv6_addrs[0].addr.b[1], 0x80U);
  pbl_test_assert(memcmp(&s_ppp->ipv6_addrs[0].addr.b[8], s_peer_iid, 8U) != 0);
}

PBL_TEST(net_ppp, retransmits_and_holds_off) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart};
  uint8_t id;

  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);
  id = prv_expect(LCP, REQ).data[1];
  prv_poll(2999U);
  prv_none();

  // Ten more requests three seconds apart, each with a new identifier
  for (int i = 0; i < 10; i++) {
    struct frame f;

    prv_poll(i == 0 ? 1U : 3000U);
    f = prv_expect(LCP, REQ);
    pbl_test_assert(f.data[1] != id);
    id = f.data[1];
  }

  // Then nothing for a while, and over again
  prv_poll(3000U);
  prv_none();
  prv_poll(4999U);
  prv_none();
  prv_poll(1U);
  (void)prv_expect(LCP, REQ);
}

PBL_TEST(net_ppp, peer_options) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart};
  struct frame f, req;

  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);
  req = prv_expect(LCP, REQ);

  // What is not known is rejected alone, as is authentication without credentials
  prv_rx_cp(LCP, REQ, 1U, (uint8_t[]){1, 4, 5, 0xDC, 13, 3, 6, 3, 4, 0xC0, 0x23, 7, 2, 8, 2}, 15U);
  f = prv_expect(LCP, REJ);
  pbl_test_assert_eq(f.len, 4U + 7U);
  pbl_test_assert(memcmp(&f.data[4], (uint8_t[]){13, 3, 6, 3, 4, 0xC0, 0x23}, 7U) == 0);

  // A receive unit smaller than IPv6 needs is answered with the least taken
  prv_rx_cp(LCP, REQ, 2U, (uint8_t[]){1, 4, 2, 0, 7, 2}, 6U);
  f = prv_expect(LCP, NAK);
  pbl_test_assert(memcmp(&f.data[4], (uint8_t[]){1, 4, 5, 0}, 4U) == 0);

  // Compressed fields are let be, and the unit is ours to send
  prv_rx_cp(LCP, REQ, 3U, (uint8_t[]){1, 4, 5, 0x78, 7, 2, 8, 2}, 8U);
  (void)prv_expect(LCP, ACK);
  pbl_test_assert_eq(s_ppp->mtu, 1400U);

  // Not whole: not answered
  prv_rx_cp(LCP, REQ, 4U, (uint8_t[]){1, 9, 5, 0x78}, 4U);
  prv_none();

  // A code not known is rejected, and our request is still the one to acknowledge
  prv_rx_cp(LCP, 33U, 5U, nullptr, 0U);
  (void)prv_expect(LCP, CODE_REJ);
  prv_ack(&req);
  pbl_test_assert(s_ppp->link_up);
}

PBL_TEST(net_ppp, authenticates) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart, .user = "me", .password = "pass"};
  struct frame f, req;
  uint8_t many[64];

  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);

  // Another protocol, or another algorithm, is answered with the best one spoken
  req = prv_expect(LCP, REQ);
  prv_rx_cp(LCP, REQ, 1U, (uint8_t[]){3, 4, 0xC2, 0x27}, 4U);
  f = prv_expect(LCP, NAK);
  pbl_test_assert_eq(f.len, 4U + 5U);
  pbl_test_assert(memcmp(&f.data[4], (uint8_t[]){3, 5, 0xC2, 0x23, 5}, 5U) == 0);
  prv_rx_cp(LCP, REQ, 2U, (uint8_t[]){3, 5, 0xC2, 0x23, 0x81}, 5U);
  f = prv_expect(LCP, NAK);
  pbl_test_assert(memcmp(&f.data[4], (uint8_t[]){3, 5, 0xC2, 0x23, 5}, 5U) == 0);

  // Answers longer than the request are cut to the options that fit
  for (size_t i = 0U; i < sizeof(many); i += 4U) {
    memcpy(&many[i], (uint8_t[]){3, 4, 0xC2, 0x27}, 4U);
  }
  prv_rx_cp(LCP, REQ, 3U, many, sizeof(many));
  f = prv_expect(LCP, NAK);
  pbl_test_assert_eq(f.len, 4U + 12U * 5U);

  // The peer may still ask for the password itself
  prv_rx_cp(LCP, REQ, 4U, (uint8_t[]){3, 4, 0xC0, 0x23}, 4U);
  (void)prv_expect(LCP, ACK);
  prv_ack(&req);
  pbl_test_assert(!s_ppp->link_up);
  f = prv_expect(PAP, 1U);
  pbl_test_assert(memcmp(&f.data[4], "\x02me\x04pass", 8U) == 0);
  prv_none();

  // Sent again until answered
  prv_poll(3000U);
  f = prv_expect(PAP, 1U);
  prv_rx_cp(PAP, 2U, f.data[1], "\x00", 1U);
  pbl_test_assert(s_ppp->link_up);
  (void)prv_expect(IPCP, REQ);
}

// LCP opened by both sides, the peer asking for CHAP with MD5
static void prv_lcp_up_chap(void) {
  struct frame req = prv_expect(LCP, REQ);

  prv_rx_cp(LCP, REQ, 1U, (uint8_t[]){3, 5, 0xC2, 0x23, 5}, 5U);
  pbl_test_assert_eq(prv_expect(LCP, ACK).data[1], 1U);
  prv_ack(&req);
  pbl_test_assert(!s_ppp->link_up);
}

static void prv_challenge(uint8_t id) {
  uint8_t msg[1 + 16 + 4] = {16};

  for (uint8_t i = 0U; i < 16U; i++) {
    msg[1U + i] = i;
  }
  memcpy(&msg[17], "peer", 4U);
  prv_rx_cp(CHAP, 1U, id, msg, sizeof(msg));
}

PBL_TEST(net_ppp, answers_challenges) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart, .user = "me", .password = "pass"};
  // MD5 of the identifier, "pass" and the bytes 0 to 15
  static const uint8_t hash7[] = {0x19, 0x4f, 0x45, 0x04, 0x04, 0xc5, 0x2c, 0x8e,
                                  0xab, 0x0b, 0x82, 0xb2, 0x72, 0x9f, 0x9d, 0x66};
  static const uint8_t hash8[] = {0xea, 0x21, 0x89, 0x4e, 0xf5, 0x87, 0x8f, 0xd8,
                                  0x10, 0xa4, 0xae, 0x58, 0x5f, 0x8d, 0xe1, 0x70};
  struct frame f;

  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);
  prv_lcp_up_chap();

  // The peer speaks first
  prv_none();
  prv_challenge(7U);
  f = prv_expect(CHAP, 2U);
  pbl_test_assert_eq(f.data[1], 7U);
  pbl_test_assert_eq(f.len, 4U + 1U + 16U + 2U);
  pbl_test_assert_eq(f.data[4], 16U);
  pbl_test_assert(memcmp(&f.data[5], hash7, 16U) == 0);
  pbl_test_assert(memcmp(&f.data[21], "me", 2U) == 0);

  // A challenge not whole is not answered, one sent again is
  prv_rx_cp(CHAP, 1U, 9U, (uint8_t[]){16, 1, 2, 3}, 4U);
  prv_rx_cp(CHAP, 1U, 9U, (uint8_t[]){0}, 1U);
  prv_none();
  prv_challenge(7U);
  (void)prv_expect(CHAP, 2U);

  prv_rx_cp(CHAP, 3U, 7U, "ok", 2U);
  pbl_test_assert(s_ppp->link_up);
  prv_network_up();

  // Again later, with the link up
  prv_challenge(8U);
  f = prv_expect(CHAP, 2U);
  pbl_test_assert(memcmp(&f.data[5], hash8, 16U) == 0);
  prv_rx_cp(CHAP, 3U, 8U, nullptr, 0U);
  pbl_test_assert(s_ppp->link_up);

  // Until it no longer takes the answer
  prv_rx_cp(CHAP, 4U, 8U, nullptr, 0U);
  (void)prv_expect(LCP, TERM_REQ);
  pbl_test_assert(!s_ppp->link_up);
}

PBL_TEST(net_ppp, challenge_refused_or_missing) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart, .user = "me"};

  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);
  prv_lcp_up_chap();
  prv_challenge(1U);
  (void)prv_expect(CHAP, 2U);
  prv_rx_cp(CHAP, 4U, 1U, "no", 2U);
  (void)prv_expect(LCP, TERM_REQ);

  // Tried again later; a peer that never challenges is given up on
  prv_poll(5000U);
  prv_lcp_up_chap();
  prv_poll(29999U);
  prv_none();
  prv_poll(1U);
  prv_none();
  prv_poll(5000U);
  (void)prv_expect(LCP, REQ);
}

PBL_TEST(net_ppp, challenge_not_asked_for) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart, .user = "me", .password = "pass"};

  // Without it negotiated, a challenge tells nothing about the password
  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);
  prv_lcp_up(false);
  prv_network_up();
  prv_challenge(1U);
  prv_none();
}

PBL_TEST(net_ppp, credentials_refused) {
  static const struct pbl_net_ppp_config cfg = {.uart = s_uart, .user = "me"};
  struct frame f;

  pbl_test_assert_eq(pbl_net_ppp_start(&cfg), 0);
  prv_lcp_up(true);
  f = prv_expect(PAP, 1U);
  pbl_test_assert(memcmp(&f.data[4], "\x02me\x00", 4U) == 0);
  prv_rx_cp(PAP, 3U, f.data[1], "\x00", 1U);

  // The link is ended, and tried again later
  (void)prv_expect(LCP, TERM_REQ);
  pbl_test_assert(!s_ppp->link_up);
  prv_poll(5000U);
  (void)prv_expect(LCP, REQ);
}

PBL_TEST(net_ppp, carries_packets) {
  const struct pbl_net_sockaddr to = {
    .family = PBL_NET_IPV4,
    .port = 9U,
    .ipv4 = {{203, 0, 113, 7}}
  };
  uint8_t pkt[64] = {0x45};
  struct pbl_net_sockaddr from;
  uint8_t buf[8];
  struct frame f;
  int s;

  prv_up();
  s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  pbl_test_assert_eq(
      pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = 7U}), 0);

  // Out as it is, to whoever it is for, without asking who has the address
  pbl_test_assert_eq(pbl_net_sendto(s, "~}\x01", 3U, &to), 3);
  pbl_test_assert(prv_next(&f));
  pbl_test_assert_eq(f.proto, IPV4);
  pbl_test_assert_eq(f.len, 20U + 8U + 3U);
  pbl_test_assert(memcmp(&f.data[12], s_addr.b, 4) == 0);
  pbl_test_assert(memcmp(&f.data[16], to.ipv4.b, 4) == 0);
  pbl_test_assert(memcmp(&f.data[28], "~}\x01", 3U) == 0);
  prv_none();

  // And in
  pbl_put_be16(20U + 8U + 2U, &pkt[2]);
  pkt[8] = 64U;
  pkt[9] = PBL_NET__IP_PROTO_UDP;
  memcpy(&pkt[12], to.ipv4.b, 4);
  memcpy(&pkt[16], s_addr.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, pkt, 20U)), &pkt[10]);
  pbl_put_be16(9U, &pkt[20]);
  pbl_put_be16(7U, &pkt[22]);
  pbl_put_be16(8U + 2U, &pkt[24]);
  memcpy(&pkt[28], "hi", 2U);
  prv_rx_frame(IPV4, pkt, 30U);
  pbl_test_assert_eq(pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT), 2);
  pbl_test_assert(memcmp(from.ipv4.b, to.ipv4.b, 4) == 0);

  pbl_net_close(s);
}

PBL_TEST(net_ppp, joins_groups) {
  struct pbl_net_sockaddr group = {.family = PBL_NET_IPV4, .ipv4 = {{239, 1, 2, 3}}};
  bool reported = false;
  struct frame f;
  int s;

  prv_up();
  s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);
  group.scope = s_ppp->index;
  pbl_test_assert_eq(pbl_net_join(s, &group), 0);

  // The report goes to the peer as any packet, with the router alert option
  while (prv_next(&f)) {
    if (f.proto == IPV4 && f.data[9] == 2U) {
      pbl_test_assert_eq(f.data[0], 0x46U);
      reported = true;
    }
  }
  pbl_test_assert(reported);

  pbl_net_close(s);
}

PBL_TEST(net_ppp, bad_frames) {
  uint8_t echo[] = {0x7E, 0xFF, 0x7D, 0x23, 0xC0, 0x21, 0x7D, 0x29, 0x7D, 0x21, 0x7D,
                    0x20, 0x7D, 0x28, 0x11, 0x22, 0x33, 0x44, 0,    0,    0x7E};
  uint32_t dropped;
  struct frame f;

  prv_up();
  dropped = s_ppp->stats.rx_dropped;

  // A wrong checksum, then an aborted frame: dropped
  prv_bytes(echo, sizeof(echo));
  prv_bytes((uint8_t[]){0x7E, 0xFF, 0x7D, 0x23, 0xC0, 0x21, 0x7D, 0x7E}, 8U);
  prv_none();
  pbl_test_assert_eq(s_ppp->stats.rx_dropped, dropped + 2U);

  // The same echo request with its checksum is answered, with our magic number
  prv_rx_cp(LCP, ECHO_REQ, 1U, (uint8_t[]){0x11, 0x22, 0x33, 0x44}, 4U);
  f = prv_expect(LCP, ECHO_REP);
  pbl_test_assert_eq(f.data[1], 1U);
  pbl_test_assert(pbl_get_be32(&f.data[4]) != 0x11223344U);

  // A protocol not spoken is rejected, a code not known too
  prv_rx_frame(0x80FDU, "\x01\x01\x00\x04", 4U);
  f = prv_expect(LCP, PROT_REJ);
  pbl_test_assert_eq(pbl_get_be16(&f.data[4]), 0x80FDU);
  prv_rx_cp(IPCP, 33U, 1U, nullptr, 0U);
  (void)prv_expect(IPCP, CODE_REJ);

  // One longer than a buffer is dropped, and the next one taken
  dropped = s_ppp->stats.rx_dropped;
  for (int i = 0; i < 2000; i++) {
    prv_bytes((uint8_t[]){0x55}, 1U);
  }
  prv_rx_cp(LCP, ECHO_REQ, 2U, (uint8_t[]){0x11, 0x22, 0x33, 0x44}, 4U);
  pbl_test_assert_eq(s_ppp->stats.rx_dropped, dropped + 1U);
  (void)prv_expect(LCP, ECHO_REP);
}

PBL_TEST(net_ppp, port_fills) {
  const struct pbl_net_sockaddr to = {
    .family = PBL_NET_IPV4,
    .port = 9U,
    .ipv4 = {{203, 0, 113, 7}}
  };
  static uint8_t data[600];
  struct frame f;
  size_t before;
  int s;

  prv_up();
  s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM);

  // A frame goes as the port has room for it
  before = s_wire_len;
  s_room = 100U;
  pbl_test_assert_eq(pbl_net_sendto(s, data, sizeof(data), &to), (int)sizeof(data));
  pbl_test_assert_eq(pbl_net__ppp_poll(), 5U);
  pbl_test_assert_eq(s_wire_len - before, 100U);
  for (int i = 0; i < 20; i++) {
    s_room = 100U;
    (void)pbl_net__ppp_poll();
  }
  pbl_test_assert(prv_next(&f));
  pbl_test_assert_eq(f.len, 20U + 8U + sizeof(data));

  // Those that find the queue full are dropped
  s_room = 0U;
  for (int i = 0; i < CONFIG_NET_BUF_TX_COUNT + 2; i++) {
    (void)pbl_net_sendto(s, data, 10U, &to);
  }
  pbl_test_assert(s_ppp->stats.tx_dropped > 0U);
  s_room = SIZE_MAX;
  pbl_test_assert(prv_next(&f));

  pbl_net_close(s);
}

PBL_TEST(net_ppp, answers_a_burst) {
  uint8_t burst[8 * 32];
  size_t n = 0U;

  prv_up();

  // More at once than the queue holds, the port taking them: all answered
  for (uint8_t id = 1U; id <= 8U; id++) {
    n += prv_frame(LCP, (uint8_t[]){ECHO_REQ, id, 0, 8, 0x41, 0x42, 0x43, 0x44}, 8U, &burst[n]);
  }
  prv_bytes(burst, n);
  for (uint8_t id = 1U; id <= 8U; id++) {
    pbl_test_assert_eq(prv_expect(LCP, ECHO_REP).data[1], id);
  }
}

PBL_TEST(net_ppp, holds_the_port_back) {
  static uint8_t burst[30 * 400];
  uint8_t req[4 + 4 + 150] = {ECHO_REQ, 0, 0, sizeof(req)};
  size_t n = 0U;

  prv_up();

  // More at once than the ring holds: the port is stopped while it is full, and nothing lost
  for (uint8_t id = 1U; id <= 30U; id++) {
    req[1] = id;
    n += prv_frame(LCP, req, sizeof(req), &burst[n]);
  }
  pbl_test_assert(n > CONFIG_NET_PPP_RX_RING_SIZE);
  prv_bytes(burst, n);
  pbl_test_assert(s_rx_cb != nullptr);
  for (uint8_t id = 1U; id <= 30U; id++) {
    pbl_test_assert_eq(prv_expect(LCP, ECHO_REP).data[1], id);
  }
}

PBL_TEST(net_ppp, peer_goes_silent) {
  struct frame f;

  prv_up();

  // An echo request every ten seconds, answered
  prv_poll(10000U);
  f = prv_expect(LCP, ECHO_REQ);
  prv_rx_cp(LCP, ECHO_REP, f.data[1], &f.data[4], 4U);
  for (int i = 0; i < 3; i++) {
    prv_poll(10000U);
    (void)prv_expect(LCP, ECHO_REQ);
    pbl_test_assert(s_ppp->link_up);
  }

  // Three unanswered: the link is down, its address gone, and established again later
  prv_poll(10000U);
  pbl_test_assert(!s_ppp->link_up);
  pbl_test_assert(!s_ppp->ipv4_set);
  prv_none();
  prv_poll(5000U);
  (void)prv_expect(LCP, REQ);
}

PBL_TEST(net_ppp, peer_ends) {
  prv_up();

  prv_rx_cp(LCP, TERM_REQ, 5U, nullptr, 0U);
  pbl_test_assert_eq(prv_expect(LCP, TERM_ACK).data[1], 5U);
  pbl_test_assert(!s_ppp->link_up);
  pbl_test_assert(!s_ppp->ipv4_set);

  // Its requests are not taken until ours go again
  prv_rx_cp(LCP, REQ, 6U, nullptr, 0U);
  (void)prv_expect(LCP, TERM_ACK);
  prv_poll(5000U);
  prv_lcp_up(false);
  prv_network_up();
  pbl_test_assert(s_ppp->ipv4_set);
}

PBL_TEST(net_ppp, peer_negotiates_again) {
  struct frame req;

  prv_up();

  // The link is down while it does, and up after
  prv_rx_cp(LCP, REQ, 20U, (uint8_t[]){5, 6, 9, 9, 9, 9}, 6U);
  pbl_test_assert(!s_ppp->link_up);
  pbl_test_assert(!s_ppp->ipv4_set);
  req = prv_expect(LCP, REQ);
  pbl_test_assert_eq(prv_expect(LCP, ACK).data[1], 20U);
  prv_ack(&req);
  pbl_test_assert(s_ppp->link_up);
  prv_network_up();
  pbl_test_assert(s_ppp->ipv4_set);
}

PBL_TEST(net_ppp, stop) {
  prv_up();

  // The peer is told, and the port released
  pbl_test_assert_eq(pbl_net_ppp_stop(), 0);
  (void)prv_expect(LCP, TERM_REQ);
  pbl_test_assert(!s_ppp->link_up);
  pbl_test_assert(!s_ppp->ipv4_set);
  pbl_test_assert(s_rx_cb == nullptr);
  pbl_test_assert_eq(pbl_net_ppp_stop(), -EALREADY);
  pbl_test_assert_eq(pbl_net__ppp_poll(), UINT32_MAX);
}

PBL_TEST(net_ppp, errors) {
  static char long_name[300];

  memset(long_name, 'a', sizeof(long_name) - 1U);
  pbl_test_assert_eq(pbl_net_ppp_start(nullptr), -EINVAL);
  pbl_test_assert_eq(pbl_net_ppp_start(&(struct pbl_net_ppp_config){0}), -EINVAL);
  pbl_test_assert_eq(
      pbl_net_ppp_start(&(struct pbl_net_ppp_config){.uart = s_uart, .password = "x"}), -EINVAL);
  pbl_test_assert_eq(
      pbl_net_ppp_start(&(struct pbl_net_ppp_config){.uart = s_uart, .user = long_name}), -EINVAL);
  pbl_test_assert_eq(pbl_net_ppp_stop(), -EALREADY);
}
