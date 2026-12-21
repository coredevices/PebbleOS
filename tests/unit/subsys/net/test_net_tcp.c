/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/socket.h>

#define ETH_LEN 14U
#define IP4_LEN 20U
#define TCP_LEN 20U

#define FIN 0x01U
#define SYN 0x02U
#define RST 0x04U
#define PSH 0x08U
#define ACK 0x10U

#define PORT      80U
#define PEER_PORT 40000U
#define PEER_ISS  1000000U
#define PEER_MSS  512U

static const struct pbl_net_ipv4_addr s_our_ip = {{192, 168, 1, 10}};
static const struct pbl_net_ipv4_addr s_peer_ip = {{192, 168, 1, 20}};

// Ports of the segments the peer sends
static uint16_t s_peer_port;
static uint16_t s_dport;

// A segment we sent, checked and taken apart
struct tseg {
  uint16_t sport;
  uint16_t dport;
  uint32_t seq;
  uint32_t ack;
  uint8_t flags;
  uint16_t wnd;
  const uint8_t *data;
  size_t len;
  uint16_t mss;
  int wscale;
};

static struct tseg prv_tx(int i) {
  const uint8_t *ip = &s_tx[i][ETH_LEN];
  const uint8_t *t = &ip[IP4_LEN];
  size_t len = s_tx_len[i] - ETH_LEN - IP4_LEN;
  size_t off = (size_t)(t[12] >> 4) * 4U;
  struct tseg s = {.wscale = -1};

  pbl_test_assert(i < s_num_tx);
  pbl_test_assert_eq(ip[9], PBL_NET__IP_PROTO_TCP);
  pbl_test_assert_eq(pbl_net__ipv4_cksum(&s_our_ip, &s_peer_ip, PBL_NET__IP_PROTO_TCP, t, len), 0);

  s.sport = pbl_get_be16(&t[0]);
  s.dport = pbl_get_be16(&t[2]);
  s.seq = pbl_get_be32(&t[4]);
  s.ack = pbl_get_be32(&t[8]);
  s.flags = t[13];
  s.wnd = pbl_get_be16(&t[14]);
  s.data = &t[off];
  s.len = len - off;

  for (size_t o = TCP_LEN; o < off;) {
    if (t[o] == 1U) {
      o++;
      continue;
    }
    if (t[o] == 0U) {
      break;
    }
    if (t[o] == 2U) {
      s.mss = pbl_get_be16(&t[o + 2U]);
    } else if (t[o] == 3U) {
      s.wscale = t[o + 2U];
    }
    o += t[o + 1U];
  }

  return s;
}

static struct tseg prv_last(void) {
  pbl_test_assert(s_num_tx > 0);
  return prv_tx(s_num_tx - 1);
}

// The peer sends a segment, options given raw
static void prv_peer_opts(uint8_t flags, uint32_t seq, uint32_t ack, uint16_t wnd,
                          const uint8_t *opts, size_t opt_len, const void *data, size_t len) {
  uint8_t f[1600];
  size_t n = net_test_eth(f, s_our_mac, s_peer_mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];
  uint8_t *t = &ip[IP4_LEN];
  size_t tlen = TCP_LEN + opt_len + len;

  memset(ip, 0, IP4_LEN + TCP_LEN);
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(IP4_LEN + tlen), &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_TCP;
  memcpy(&ip[12], s_peer_ip.b, 4);
  memcpy(&ip[16], s_our_ip.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);

  pbl_put_be16(s_peer_port, &t[0]);
  pbl_put_be16(s_dport, &t[2]);
  pbl_put_be32(seq, &t[4]);
  pbl_put_be32(ack, &t[8]);
  t[12] = (uint8_t)(((TCP_LEN + opt_len) / 4U) << 4);
  t[13] = flags;
  pbl_put_be16(wnd, &t[14]);
  if (opt_len) {
    memcpy(&t[TCP_LEN], opts, opt_len);
  }
  if (len) {
    memcpy(&t[TCP_LEN + opt_len], data, len);
  }
  pbl_put_be16(pbl_net__ipv4_cksum(&s_peer_ip, &s_our_ip, PBL_NET__IP_PROTO_TCP, t, tlen), &t[16]);

  net_test_rx(f, n + IP4_LEN + tlen);
}

static void prv_peer(uint8_t flags, uint32_t seq, uint32_t ack, uint16_t wnd, const void *data,
                     size_t len) {
  prv_peer_opts(flags, seq, ack, wnd, nullptr, 0U, data, len);
}

static void prv_peer_syn(uint32_t seq) {
  static const uint8_t opts[] = {2, 4, PEER_MSS >> 8, PEER_MSS & 0xFF, 1, 3, 3, 2};

  prv_peer_opts(SYN, seq, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
}

static void prv_learn_peer(void) {
  uint8_t f[64];
  size_t n = net_test_eth(f, s_bcast_mac, s_peer_mac, PBL_NET__ETHERTYPE_ARP);
  uint8_t *p = &f[n];

  pbl_put_be16(1U, &p[0]);
  pbl_put_be16(PBL_NET__ETHERTYPE_IPV4, &p[2]);
  p[4] = 6U;
  p[5] = 4U;
  pbl_put_be16(1U, &p[6]);
  memcpy(&p[8], s_peer_mac, 6);
  memcpy(&p[14], s_peer_ip.b, 4);
  memset(&p[18], 0, 6);
  memcpy(&p[24], s_our_ip.b, 4);
  net_test_rx(f, n + 28U);
  s_num_tx = 0;
}

static void prv_tick(uint64_t ms) {
  for (uint64_t t = 0U; t < ms; t += 100U) {
    s_now_ms += 100U;
    (void)pbl_net__tcp_tick();
    pbl_net__tcp_keepalive_tick();
  }
}

static int prv_listener(int backlog) {
  int l = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);

  pbl_test_assert(l >= 0);
  pbl_test_assert_eq(
      pbl_net_bind(l, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = PORT}), 0);
  pbl_test_assert_eq(pbl_net_listen(l, backlog), 0);
  return l;
}

// A connection accepted from the peer: returns its socket, and our ISS
static int prv_established(int l, uint32_t *iss) {
  struct pbl_net_sockaddr from;
  struct tseg sa;
  int s;

  s_num_tx = 0;
  prv_peer_syn(PEER_ISS);
  pbl_test_assert_eq(s_num_tx, 1);
  sa = prv_tx(0);
  pbl_test_assert_eq(sa.flags, SYN | ACK);
  pbl_test_assert_eq(sa.ack, PEER_ISS + 1U);
  *iss = sa.seq;

  pbl_test_assert_eq(pbl_net_accept(l, nullptr, PBL_NO_WAIT), -EAGAIN);
  prv_peer(ACK, PEER_ISS + 1U, *iss + 1U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net_get_local(l, &from), 0);
  pbl_test_assert_eq(from.port, PORT);
  pbl_test_assert_eq(pbl_net_get_peer(l, &from), -ENOTCONN);
  s = pbl_net_accept(l, &from, PBL_NO_WAIT);
  pbl_test_assert(s >= 0);
  pbl_test_assert_eq(from.port, PEER_PORT);
  pbl_test_assert(memcmp(from.ipv4.b, s_peer_ip.b, 4) == 0);
  pbl_test_assert_eq(pbl_net_get_peer(s, &from), 0);
  pbl_test_assert_eq(from.port, PEER_PORT);
  pbl_test_assert_mem_eq(from.ipv4.b, s_peer_ip.b, 4);
  pbl_test_assert_eq(pbl_net_get_local(s, &from), 0);
  pbl_test_assert_eq(from.port, PORT);
  pbl_test_assert_mem_eq(from.ipv4.b, s_our_ip.b, 4);
  s_num_tx = 0;

  return s;
}

PBL_TEST_SETUP(net_tcp) {
  net_test_setup();
  pbl_net__arp_reset(&s_nif);
  pbl_net__icmpv4_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_test_assert_eq(pbl_net__random_init(), 0);
  s_nif.ipv4_set = true;
  s_nif.ipv4_addr = s_our_ip;
  s_nif.ipv4_mask = (struct pbl_net_ipv4_addr){{255, 255, 255, 0}};
  s_peer_port = PEER_PORT;
  s_dport = PORT;
  prv_learn_peer();
}

PBL_TEST_TEARDOWN(net_tcp) {
  pbl_net__arp_reset(&s_nif);
  net_test_assert_no_leak();
}

PBL_TEST(net_tcp, passive_open_and_data) {
  int l = prv_listener(2);
  uint8_t buf[32];
  struct tseg t;
  uint32_t iss;
  int s;

  s_num_tx = 0;
  prv_peer_syn(PEER_ISS);
  t = prv_last();
  // The window scale is answered, ours 0, and our MSS is the link's
  pbl_test_assert_eq(t.wscale, 0);
  pbl_test_assert_eq(t.mss, 1460U);
  pbl_test_assert_eq(t.dport, PEER_PORT);
  iss = t.seq;
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 1000U, nullptr, 0U);
  s = pbl_net_accept(l, nullptr, PBL_NO_WAIT);
  pbl_test_assert(s >= 0);

  // One segment is acknowledged late, two at once
  s_num_tx = 0;
  prv_peer(ACK | PSH, PEER_ISS + 1U, iss + 1U, 1000U, "hello", 5U);
  pbl_test_assert_eq(s_num_tx, 0);
  prv_tick(200U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_last().ack, PEER_ISS + 6U);

  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 5);
  pbl_test_assert(memcmp(buf, "hello", 5) == 0);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -EAGAIN);

  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_send(s, "world", 5U, PBL_NO_WAIT), 5);
  pbl_test_assert_eq(s_num_tx, 1);
  t = prv_last();
  pbl_test_assert_eq(t.flags, ACK | PSH);
  pbl_test_assert_eq(t.seq, iss + 1U);
  pbl_test_assert_eq(t.len, 5U);
  pbl_test_assert(memcmp(t.data, "world", 5) == 0);

  prv_peer(ACK, PEER_ISS + 6U, iss + 6U, 1000U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].tx_len, 0U);
}

PBL_TEST(net_tcp, active_open) {
  static const uint8_t opts[] = {2, 4, PEER_MSS >> 8, PEER_MSS & 0xFF};
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  const struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = PEER_PORT, .ipv4 = s_peer_ip};
  struct pbl_net_sockaddr addr;
  struct tseg t;

  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_get_local(s, &addr), 0);
  pbl_test_assert_eq(addr.port, 0U);
  pbl_test_assert_eq(pbl_net_get_peer(s, &addr), -ENOTCONN);
  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EINPROGRESS);
  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EALREADY);
  t = prv_last();
  pbl_test_assert_eq(t.flags, SYN);
  pbl_test_assert(t.sport >= 49152U);
  // The address it sends from, and its peer, from then on
  pbl_test_assert_eq(pbl_net_get_local(s, &addr), 0);
  pbl_test_assert_eq(addr.port, t.sport);
  pbl_test_assert_mem_eq(addr.ipv4.b, s_our_ip.b, 4);
  pbl_test_assert_eq(pbl_net_get_peer(s, &addr), 0);
  pbl_test_assert_eq(addr.port, PEER_PORT);
  pbl_test_assert_eq(t.dport, PEER_PORT);
  pbl_test_assert_eq(t.wscale, 0);
  pbl_test_assert_eq(t.mss, 1460U);

  // Data queued before the connection is up goes with its ACK
  pbl_test_assert_eq(pbl_net_send(s, "hi", 2U, PBL_NO_WAIT), 2);

  // The SYN is sent again until answered
  s_num_tx = 0;
  prv_tick(1000U);
  pbl_test_assert_eq(prv_last().flags, SYN);
  pbl_test_assert_eq(prv_last().seq, t.seq);

  s_num_tx = 0;
  s_dport = t.sport;
  prv_peer_opts(SYN | ACK, PEER_ISS, t.seq + 1U, 65535U, opts, sizeof(opts), nullptr, 0U);
  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EISCONN);
  t = prv_last();
  pbl_test_assert_eq(t.flags, ACK | PSH);
  pbl_test_assert_eq(t.ack, PEER_ISS + 1U);
  pbl_test_assert_eq(t.len, 2U);
}

PBL_TEST(net_tcp, active_open_refused) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  const struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = PEER_PORT, .ipv4 = s_peer_ip};
  uint8_t buf[4];
  struct tseg t;

  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EINPROGRESS);
  t = prv_last();
  s_dport = t.sport;

  // A reset that does not acknowledge the SYN is not taken
  prv_peer(RST | ACK, 0U, t.seq + 5U, 0U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -EAGAIN);

  prv_peer(RST | ACK, 0U, t.seq + 1U, 0U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -ECONNREFUSED);
  pbl_test_assert_eq(pbl_net_close(s), 0);
}

PBL_TEST(net_tcp, reset_for_closed_ports) {
  struct tseg t;

  s_num_tx = 0;
  prv_peer(SYN, PEER_ISS, 0U, 65535U, nullptr, 0U);
  t = prv_last();
  pbl_test_assert_eq(t.flags, RST | ACK);
  pbl_test_assert_eq(t.seq, 0U);
  pbl_test_assert_eq(t.ack, PEER_ISS + 1U);

  prv_peer(ACK, PEER_ISS, 12345U, 65535U, "x", 1U);
  t = prv_last();
  pbl_test_assert_eq(t.flags, RST);
  pbl_test_assert_eq(t.seq, 12345U);

  // Never a reset for a reset
  s_num_tx = 0;
  prv_peer(RST, PEER_ISS, 0U, 0U, nullptr, 0U);
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_tcp, blind_resets_and_syns_challenged) {
  int l = prv_listener(2);
  uint8_t buf[8];
  uint32_t iss;
  int s = prv_established(l, &iss);

  // In the window, not exactly at rcv_nxt: challenged, not taken
  prv_peer(RST, PEER_ISS + 100U, 0U, 0U, nullptr, 0U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_last().flags, ACK);
  pbl_test_assert_eq(prv_last().ack, PEER_ISS + 1U);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -EAGAIN);

  // Out of the window: dropped
  s_num_tx = 0;
  prv_peer(RST, PEER_ISS + 1000000U, 0U, 0U, nullptr, 0U);
  pbl_test_assert_eq(s_num_tx, 0);

  // A SYN on a connection is challenged
  prv_peer_syn(PEER_ISS + 1U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_last().flags, ACK);

  // An ACK of data never sent is challenged and dropped
  s_num_tx = 0;
  prv_peer(ACK, PEER_ISS + 1U, iss + 1000U, 65535U, "data", 4U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -EAGAIN);

  // Exactly at rcv_nxt it resets the connection
  prv_peer(RST, PEER_ISS + 1U, 0U, 0U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -ECONNRESET);
  pbl_test_assert_eq(pbl_net_send(s, "x", 1U, PBL_NO_WAIT), -ECONNRESET);
  pbl_test_assert_eq(pbl_net_close(s), 0);
}

PBL_TEST(net_tcp, out_of_order_reassembled) {
  int l = prv_listener(2);
  uint8_t buf[32];
  uint32_t iss;
  int s = prv_established(l, &iss);

  prv_peer(ACK, PEER_ISS + 6U, iss + 1U, 65535U, "world", 5U);
  // A gap is told at once
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_last().ack, PEER_ISS + 1U);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -EAGAIN);

  prv_peer(ACK, PEER_ISS + 11U, iss + 1U, 65535U, "!", 1U);
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, "hello", 5U);
  pbl_test_assert_eq(prv_last().ack, PEER_ISS + 12U);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 11);
  pbl_test_assert(memcmp(buf, "helloworld!", 11) == 0);
}

PBL_TEST(net_tcp, retransmitted_then_given_up) {
  int l = prv_listener(2);
  uint8_t buf[8];
  uint32_t iss;
  int s = prv_established(l, &iss);
  int sent = 0;

  pbl_test_assert_eq(pbl_net_send(s, "data", 4U, PBL_NO_WAIT), 4);
  s_num_tx = 0;

  // Each timeout sends it again, waiting twice as long, until the connection gives up
  for (int i = 0; i < 300 && pbl_net__tcp_conns[1].state != PBL_NET__TCP_CLOSED; i++) {
    prv_tick(1000U);
    for (; sent < s_num_tx; sent++) {
      struct tseg t = prv_tx(sent);

      if ((t.flags & RST) == 0U) {
        pbl_test_assert_eq(t.seq, iss + 1U);
        pbl_test_assert_eq(t.len, 4U);
      }
    }
    s_num_tx = 0;
    sent = 0;
  }

  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -ETIMEDOUT);
}

PBL_TEST(net_tcp, fast_retransmit) {
  int l = prv_listener(2);
  uint8_t data[2048];
  uint32_t iss;
  int s = prv_established(l, &iss);
  struct tseg t;

  memset(data, 0x5A, sizeof(data));
  pbl_test_assert_eq(pbl_net_send(s, data, sizeof(data), PBL_NO_WAIT), 2048);
  pbl_test_assert(s_num_tx >= 3);
  pbl_test_assert_eq(prv_tx(0).len, PEER_MSS);

  // The first segment lost: three duplicate ACKs bring it back
  s_num_tx = 0;
  for (int i = 0; i < 3; i++) {
    prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  }
  pbl_test_assert(s_num_tx >= 1);
  t = prv_tx(0);
  pbl_test_assert_eq(t.seq, iss + 1U);
  pbl_test_assert_eq(t.len, PEER_MSS);
}

PBL_TEST(net_tcp, zero_window_probed_then_given_up) {
  int l = prv_listener(2);
  uint8_t buf[8];
  uint32_t iss;
  int s = prv_established(l, &iss);
  int probes = 0;

  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 0U, nullptr, 0U);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_send(s, "data", 4U, PBL_NO_WAIT), 4);
  pbl_test_assert_eq(s_num_tx, 0);

  // Probes below the window, answered with the window still shut, until it has been too long
  for (int i = 0; i < 200 && pbl_net__tcp_conns[1].state != PBL_NET__TCP_CLOSED; i++) {
    prv_tick(1000U);
    for (int j = 0; j < s_num_tx; j++) {
      struct tseg t = prv_tx(j);

      if ((t.flags & RST) == 0U) {
        pbl_test_assert_eq(t.seq, iss);
        pbl_test_assert_eq(t.len, 0U);
        probes++;
        prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 0U, nullptr, 0U);
      }
    }
    s_num_tx = 0;
  }

  pbl_test_assert(probes >= 3);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -ETIMEDOUT);
}

PBL_TEST(net_tcp, window_opening_sends) {
  int l = prv_listener(2);
  uint32_t iss;
  int s = prv_established(l, &iss);

  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 0U, nullptr, 0U);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_send(s, "data", 4U, PBL_NO_WAIT), 4);
  pbl_test_assert_eq(s_num_tx, 0);

  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 100U, nullptr, 0U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_last().len, 4U);
}

PBL_TEST(net_tcp, active_close) {
  int l = prv_listener(2);
  uint32_t iss;
  int s = prv_established(l, &iss);
  struct tseg t;

  pbl_test_assert_eq(pbl_net_shutdown(s), 0);
  t = prv_last();
  pbl_test_assert_eq(t.flags, FIN | ACK);
  pbl_test_assert_eq(t.seq, iss + 1U);
  pbl_test_assert_eq(pbl_net_send(s, "x", 1U, PBL_NO_WAIT), -EPIPE);

  prv_peer(ACK, PEER_ISS + 1U, iss + 2U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_FIN_WAIT_2);

  // Receiving goes on until the peer's FIN
  s_num_tx = 0;
  prv_peer(ACK | FIN, PEER_ISS + 1U, iss + 2U, 65535U, "bye", 3U);
  pbl_test_assert_eq(prv_last().ack, PEER_ISS + 5U);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_TIME_WAIT);

  uint8_t buf[8];
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 3);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 0);
  pbl_test_assert_eq(pbl_net_close(s), 0);

  prv_tick(61000U);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_FREE);
}

PBL_TEST(net_tcp, passive_close) {
  int l = prv_listener(2);
  uint8_t buf[8];
  uint32_t iss;
  int s = prv_established(l, &iss);

  prv_peer(ACK | FIN, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(prv_last().ack, PEER_ISS + 2U);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 0);

  // Sending still works, then the close sends our FIN
  pbl_test_assert_eq(pbl_net_send(s, "last", 4U, PBL_NO_WAIT), 4);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_close(s), 0);
  prv_peer(ACK, PEER_ISS + 2U, iss + 5U, 65535U, nullptr, 0U);
  pbl_test_assert(s_num_tx >= 1);
  pbl_test_assert(prv_last().flags & FIN);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_LAST_ACK);

  prv_peer(ACK, PEER_ISS + 2U, iss + 6U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_FREE);
}

PBL_TEST(net_tcp, close_with_unread_data_resets) {
  int l = prv_listener(2);
  uint32_t iss;
  int s = prv_established(l, &iss);

  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, "unread", 6U);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_close(s), 0);
  pbl_test_assert(prv_last().flags & RST);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_FREE);
}

PBL_TEST(net_tcp, syn_cookies_past_the_backlog) {
  static const uint8_t opts[] = {2, 4, 0x05, 0xB4};
  int l = prv_listener(1);
  uint32_t iss, cookie;
  uint8_t buf[8];
  struct tseg t;
  int b, c;

  // The first handshake fills the backlog
  s_num_tx = 0;
  prv_peer_syn(PEER_ISS);
  iss = prv_last().seq;

  // The second is answered without state
  s_peer_port = PEER_PORT + 1U;
  s_num_tx = 0;
  prv_peer_opts(SYN, PEER_ISS + 5000U, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  t = prv_last();
  pbl_test_assert_eq(t.flags, SYN | ACK);
  pbl_test_assert_eq(t.ack, PEER_ISS + 5001U);
  pbl_test_assert_eq(t.wscale, -1);
  cookie = t.seq;
  pbl_test_assert_eq(pbl_net__tcp_conns[2].state, PBL_NET__TCP_FREE);

  // A wrong cookie gets a reset
  s_num_tx = 0;
  prv_peer(ACK, PEER_ISS + 5001U, cookie + 2U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(prv_last().flags, RST);

  // A handshake in progress leaves room: the right cookie opens the connection, the MSS kept in it
  prv_peer(ACK, PEER_ISS + 5001U, cookie + 1U, 65535U, "ping", 4U);
  b = pbl_net_accept(l, nullptr, PBL_NO_WAIT);
  pbl_test_assert(b >= 0);
  pbl_test_assert_eq(pbl_net__tcp_conns[2].mss, 1460U);
  pbl_test_assert_eq(pbl_net_recv(b, buf, sizeof(buf), PBL_NO_WAIT), 4);
  pbl_test_assert(memcmp(buf, "ping", 4) == 0);

  // A peer asking for less than any MSS a cookie holds gets no answer
  s_peer_port = PEER_PORT + 2U;
  s_num_tx = 0;
  prv_peer_syn(PEER_ISS + 9000U);
  pbl_test_assert_eq(s_num_tx, 0);

  // A connection done and not accepted fills the backlog: the right cookie is not taken, nor
  // reset, until there is room
  prv_peer_opts(SYN, PEER_ISS + 9000U, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  cookie = prv_last().seq;
  s_peer_port = PEER_PORT;
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  s_peer_port = PEER_PORT + 2U;
  s_num_tx = 0;
  prv_peer(ACK, PEER_ISS + 9001U, cookie + 1U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(s_num_tx, 0);

  // The connection waiting is accepted, reset by its peer and closed, which frees its place
  c = pbl_net_accept(l, nullptr, PBL_NO_WAIT);
  pbl_test_assert(c >= 0);
  s_peer_port = PEER_PORT;
  prv_peer(RST, PEER_ISS + 1U, 0U, 0U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net_close(c), 0);
  s_peer_port = PEER_PORT + 2U;
  prv_peer(ACK, PEER_ISS + 9001U, cookie + 1U, 65535U, "pong", 4U);
  pbl_test_assert(pbl_net_accept(l, nullptr, PBL_NO_WAIT) >= 0);
}

PBL_TEST(net_tcp, syn_dropped_while_the_backlog_is_full) {
  static const uint8_t opts[] = {2, 4, 0x05, 0xB4};
  int l = prv_listener(1);
  uint32_t iss;

  // One connection done, not accepted
  prv_peer_syn(PEER_ISS);
  iss = prv_last().seq;
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);

  // Unanswered, so that the peer sends it again, and no state kept
  s_peer_port = PEER_PORT + 1U;
  s_num_tx = 0;
  prv_peer_opts(SYN, PEER_ISS + 5000U, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(pbl_net__tcp_conns[2].state, PBL_NET__TCP_FREE);

  // Answered once the connection waiting is accepted
  pbl_test_assert(pbl_net_accept(l, nullptr, PBL_NO_WAIT) >= 0);
  prv_peer_opts(SYN, PEER_ISS + 5000U, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  pbl_test_assert_eq(prv_last().flags, SYN | ACK);
}

PBL_TEST(net_tcp, syn_cookies_past_a_full_table) {
  static const uint8_t opts[] = {2, 4, 0x05, 0xB4};
  int l = prv_listener(5);
  uint32_t cookie;
  struct tseg t;

  // Half-open handshakes take every free connection
  for (uint16_t i = 0U; i < 2U; i++) {
    s_peer_port = (uint16_t)(PEER_PORT + i);
    prv_peer_syn(PEER_ISS + i * 1000U);
  }
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_SYN_RCVD);
  pbl_test_assert_eq(pbl_net__tcp_conns[2].state, PBL_NET__TCP_SYN_RCVD);

  // The next is answered with a cookie
  s_peer_port = PEER_PORT + 2U;
  s_num_tx = 0;
  prv_peer_opts(SYN, PEER_ISS + 5000U, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  t = prv_last();
  pbl_test_assert_eq(t.flags, SYN | ACK);
  cookie = t.seq;

  // Completed, it takes the place of the oldest half-open handshake
  prv_peer(ACK, PEER_ISS + 5001U, cookie + 1U, 65535U, nullptr, 0U);
  pbl_test_assert(pbl_net_accept(l, nullptr, PBL_NO_WAIT) >= 0);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].remote.port, PEER_PORT + 2U);
  pbl_test_assert_eq(pbl_net__tcp_conns[2].state, PBL_NET__TCP_SYN_RCVD);
}

// Sends 1500 bytes and the FIN, then times out once: only the first segment goes again
static int prv_fin_timed_out(int l, uint32_t *iss) {
  uint8_t data[1500];
  int s = prv_established(l, iss);
  struct tseg t;

  memset(data, 0x5A, sizeof(data));
  pbl_test_assert_eq(pbl_net_send(s, data, sizeof(data), PBL_NO_WAIT), 1500);
  pbl_test_assert_eq(pbl_net_shutdown(s), 0);
  t = prv_last();
  pbl_test_assert_eq(t.flags & FIN, FIN);
  pbl_test_assert_eq(t.seq + t.len, *iss + 1501U);

  s_num_tx = 0;
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_tx(0).seq, *iss + 1U);
  pbl_test_assert_eq(prv_tx(0).flags & FIN, 0);
  s_num_tx = 0;

  return s;
}

PBL_TEST(net_tcp, fin_acked_after_a_timeout) {
  int l = prv_listener(2);
  uint32_t iss;

  (void)prv_fin_timed_out(l, &iss);

  // The FIN sent before the timeout is acknowledged with all the data: it is not sent again
  prv_peer(ACK, PEER_ISS + 1U, iss + 1502U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_FIN_WAIT_2);
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_tcp, fin_sent_again_in_place) {
  int l = prv_listener(2);
  uint32_t iss;
  struct tseg t;

  (void)prv_fin_timed_out(l, &iss);

  // Only the data acknowledged: the FIN goes again where it was
  prv_peer(ACK, PEER_ISS + 1U, iss + 1501U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(s_num_tx, 1);
  t = prv_last();
  pbl_test_assert_eq(t.flags, FIN | ACK);
  pbl_test_assert_eq(t.seq, iss + 1501U);
  pbl_test_assert_eq(t.len, 0U);

  prv_peer(ACK, PEER_ISS + 1U, iss + 1502U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_FIN_WAIT_2);
}

PBL_TEST(net_tcp, small_window_filled_when_held) {
  int l = prv_listener(2);
  uint8_t data[200];
  uint32_t iss;
  int s = prv_established(l, &iss);

  // A window too small for a segment holds the data: 100 bytes, scaled by 4
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 25U, nullptr, 0U);
  s_num_tx = 0;
  memset(data, 0x5A, sizeof(data));
  pbl_test_assert_eq(pbl_net_send(s, data, sizeof(data), PBL_NO_WAIT), 200);
  pbl_test_assert_eq(s_num_tx, 0);

  // No update comes: what the window takes goes anyway
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_last().seq, iss + 1U);
  pbl_test_assert_eq(prv_last().len, 100U);

  // Lost: the timeout sends it again, small as it is
  s_num_tx = 0;
  prv_tick(1000U);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_last().seq, iss + 1U);
  pbl_test_assert_eq(prv_last().len, 100U);
}

// Closes first, leaving the connection in TIME_WAIT with no socket
static void prv_time_wait(int s, uint32_t iss) {
  pbl_test_assert_eq(pbl_net_shutdown(s), 0);
  prv_peer(ACK, PEER_ISS + 1U, iss + 2U, 65535U, nullptr, 0U);
  prv_peer(ACK | FIN, PEER_ISS + 1U, iss + 2U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net_close(s), 0);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_TIME_WAIT);
}

PBL_TEST(net_tcp, socket_takes_a_time_wait_slot) {
  int l = prv_listener(2);
  uint32_t iss;

  prv_time_wait(prv_established(l, &iss), iss);

  pbl_test_assert(pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM) >= 0);
  pbl_test_assert(pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM) >= 0);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_CLOSED);
}

PBL_TEST(net_tcp, connect_refuses_a_pair_in_use) {
  int l = prv_listener(2);
  const struct pbl_net_sockaddr here = {.family = PBL_NET_IPV4, .port = PORT};
  struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = PEER_PORT, .ipv4 = s_peer_ip};
  uint32_t iss;
  int s;

  prv_time_wait(prv_established(l, &iss), iss);
  pbl_test_assert_eq(pbl_net_close(l), 0);

  s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  pbl_test_assert_eq(pbl_net_bind(s, &here), 0);
  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EADDRNOTAVAIL);

  to.port = PEER_PORT + 1U;
  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EINPROGRESS);
}

PBL_TEST(net_tcp, active_open_without_mss) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  const struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = PEER_PORT, .ipv4 = s_peer_ip};
  struct tseg t;

  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EINPROGRESS);
  t = prv_last();
  s_dport = t.sport;

  // A SYN-ACK without the option: the default MSS, not the link's
  prv_peer(SYN | ACK, PEER_ISS, t.seq + 1U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net__tcp_conns[0].state, PBL_NET__TCP_ESTABLISHED);
  pbl_test_assert_eq(pbl_net__tcp_conns[0].mss, 536U);
}

PBL_TEST(net_tcp, malformed_dropped) {
  int l = prv_listener(2);
  uint8_t f[128];
  size_t n;

  (void)l;
  (void)f;
  (void)n;
  s_num_tx = 0;

  // SYN and FIN together
  prv_peer(SYN | FIN, PEER_ISS, 0U, 65535U, nullptr, 0U);
  // Options running past the header
  {
    static const uint8_t opts[] = {2, 8, 0, 0};

    prv_peer_opts(SYN, PEER_ISS, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  }
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_FREE);
}

PBL_TEST(net_tcp, full_receive_buffer) {
  int l = prv_listener(2);
  uint8_t data[512], buf[2048];
  uint32_t iss, seq = PEER_ISS + 1U;
  int s = prv_established(l, &iss);

  memset(data, 0x33, sizeof(data));
  for (int i = 0; i < 4; i++) {
    prv_peer(ACK, seq, iss + 1U, 65535U, data, sizeof(data));
    seq += sizeof(data);
  }
  prv_tick(200U);
  // The buffer full, the window is shut, and more is not taken
  pbl_test_assert_eq(prv_last().wnd, 0U);
  prv_peer(ACK, seq, iss + 1U, 65535U, data, sizeof(data));
  pbl_test_assert_eq(prv_last().ack, seq);

  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 2048);
  // Reading opens it again, and the peer is told
  pbl_test_assert(prv_last().wnd >= 1024U);
}

PBL_TEST(net_tcp, address_gone_aborts) {
  static const struct pbl_net_ipv4_addr mask = {{255, 255, 255, 0}};
  static const struct pbl_net_ipv4_addr other = {{192, 168, 1, 11}};
  int l = prv_listener(2);
  uint8_t buf[8];
  uint32_t iss;
  int s = prv_established(l, &iss);

  // The same address set again keeps the connection
  pbl_net__ipv4_set_addr(&s_nif, &s_our_ip, &mask, nullptr);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -EAGAIN);

  // Another one ends it at once, with nothing sent from either
  pbl_net__ipv4_set_addr(&s_nif, &other, &mask, nullptr);
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -ECONNABORTED);
  pbl_test_assert_eq(pbl_net_send(s, "x", 1U, PBL_NO_WAIT), -ECONNABORTED);
  pbl_test_assert_eq(pbl_net_close(s), 0);
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(pbl_net__tcp_conns[1].state, PBL_NET__TCP_FREE);

  // The listener on any address stays
  pbl_test_assert_eq(pbl_net__tcp_conns[0].state, PBL_NET__TCP_LISTEN);
  pbl_test_assert_eq(pbl_net_close(l), 0);
}

static uint8_t prv_poll1(int s, uint8_t events) {
  struct pbl_net_pollfd p = {.fd = s, .events = events};

  pbl_test_assert_eq(pbl_net_poll(&p, 1U, PBL_NO_WAIT), p.revents != 0U ? 1 : 0);
  return p.revents;
}

PBL_TEST(net_tcp, poll) {
  static uint8_t big[CONFIG_NET_TCP_TX_BYTES];
  const uint8_t both = PBL_NET_POLLIN | PBL_NET_POLLOUT;
  int l = prv_listener(2);
  struct pbl_net_pollfd fds[3];
  uint8_t buf[8];
  uint32_t iss;
  int s;

  // A listener is ready once a handshake is done
  s_num_tx = 0;
  prv_peer_syn(PEER_ISS);
  iss = prv_last().seq;
  pbl_test_assert_eq(prv_poll1(l, both), 0U);
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(prv_poll1(l, both), PBL_NET_POLLIN);
  s = pbl_net_accept(l, nullptr, PBL_NO_WAIT);
  pbl_test_assert(s >= 0);
  pbl_test_assert_eq(prv_poll1(l, both), 0U);

  // Room to send, then data to receive; only what is asked for is told
  pbl_test_assert_eq(prv_poll1(s, both), PBL_NET_POLLOUT);
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, "data", 4U);
  pbl_test_assert_eq(prv_poll1(s, both), both);
  pbl_test_assert_eq(prv_poll1(s, PBL_NET_POLLIN), PBL_NET_POLLIN);

  // A full send buffer has no room
  pbl_test_assert_eq(pbl_net_send(s, big, sizeof(big), PBL_NO_WAIT), (int)sizeof(big));
  pbl_test_assert_eq(prv_poll1(s, PBL_NET_POLLOUT), 0U);

  // Several at once, an invalid one and one left out
  fds[0] = (struct pbl_net_pollfd){.fd = l, .events = PBL_NET_POLLIN};
  fds[1] = (struct pbl_net_pollfd){.fd = s, .events = both};
  fds[2] = (struct pbl_net_pollfd){.fd = -1, .events = both};
  pbl_test_assert_eq(pbl_net_poll(fds, 3U, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(fds[0].revents, 0U);
  pbl_test_assert_eq(fds[1].revents, PBL_NET_POLLIN);
  pbl_test_assert_eq(fds[2].revents, 0U);

  // The end of the stream is there to read once the data is
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 4);
  pbl_test_assert_eq(prv_poll1(s, PBL_NET_POLLIN), 0U);
  prv_peer(ACK | FIN, PEER_ISS + 5U, iss + 1U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(prv_poll1(s, PBL_NET_POLLIN), PBL_NET_POLLIN);

  // A reset is an error, always told
  prv_peer(RST, PEER_ISS + 6U, 0U, 0U, nullptr, 0U);
  pbl_test_assert_eq(prv_poll1(s, 0U), PBL_NET_POLLERR | PBL_NET_POLLHUP);

  pbl_test_assert_eq(pbl_net_close(s), 0);
  pbl_test_assert_eq(prv_poll1(s, both), PBL_NET_POLLNVAL);
  pbl_test_assert_eq(pbl_net_poll(nullptr, 1U, PBL_NO_WAIT), -EINVAL);
}

PBL_TEST(net_tcp, poll_connect) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
  const struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = PEER_PORT, .ipv4 = s_peer_ip};
  struct tseg t;

  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EINPROGRESS);
  pbl_test_assert_eq(prv_poll1(s, PBL_NET_POLLIN | PBL_NET_POLLOUT), 0U);
  t = prv_last();
  s_dport = t.sport;
  prv_peer(RST | ACK, 0U, t.seq + 1U, 0U, nullptr, 0U);
  pbl_test_assert_eq(prv_poll1(s, PBL_NET_POLLOUT), PBL_NET_POLLERR | PBL_NET_POLLHUP);
}

PBL_TEST(net_tcp, keepalive) {
  static const struct pbl_net_keepalive ka = {.idle_s = 10U, .interval_s = 2U, .count = 3U};
  int l = prv_listener(2);
  uint8_t buf[4];
  uint32_t iss;
  struct tseg t;
  int s;

  // Taken from the listener
  pbl_test_assert_eq(pbl_net_set_keepalive(l, &ka), 0);
  s = prv_established(l, &iss);

  // Idle, which needs no fast timer: a probe below the window, answered, then idle again
  prv_tick(9900U);
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert(!pbl_net__tcp_tick());
  prv_tick(100U);
  pbl_test_assert_eq(s_num_tx, 1);
  t = prv_last();
  pbl_test_assert_eq(t.flags, ACK);
  pbl_test_assert_eq(t.seq, iss);
  pbl_test_assert_eq(t.len, 0U);
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  s_num_tx = 0;
  prv_tick(9900U);
  pbl_test_assert_eq(s_num_tx, 0);

  // Data received counts as the peer being there
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, "ping", 4U);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), 4);
  prv_tick(200U);
  pbl_test_assert_eq(prv_last().ack, PEER_ISS + 5U);
  s_num_tx = 0;
  prv_tick(9700U);
  pbl_test_assert_eq(s_num_tx, 0);

  // Unanswered: three probes, then a reset
  prv_tick(100U);
  pbl_test_assert_eq(s_num_tx, 1);
  prv_tick(2000U);
  prv_tick(2000U);
  pbl_test_assert_eq(s_num_tx, 3);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -EAGAIN);
  prv_tick(2000U);
  pbl_test_assert_eq(s_num_tx, 4);
  pbl_test_assert(prv_last().flags & RST);
  pbl_test_assert_eq(pbl_net_recv(s, buf, sizeof(buf), PBL_NO_WAIT), -ETIMEDOUT);
}

PBL_TEST(net_tcp, small_segments_wait_unless_told) {
  int l = prv_listener(2);
  uint32_t iss;
  int s;

  pbl_test_assert_eq(pbl_net_set_nodelay(99, true), -EBADF);

  // Data less than a segment waits for the data before it to be acknowledged
  s = prv_established(l, &iss);
  pbl_test_assert_eq(pbl_net_send(s, "a", 1U, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(pbl_net_send(s, "b", 1U, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(s_num_tx, 1);

  // What was held goes once told not to wait, and what comes after at once
  pbl_test_assert_eq(pbl_net_set_nodelay(s, true), 0);
  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert_eq(prv_last().seq, iss + 2U);
  pbl_test_assert_eq(pbl_net_send(s, "c", 1U, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(s_num_tx, 3);

  pbl_test_assert_eq(pbl_net_set_nodelay(s, false), 0);
  pbl_test_assert_eq(pbl_net_send(s, "d", 1U, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(s_num_tx, 3);
}

PBL_TEST(net_tcp, small_segments_as_the_listener) {
  int l = prv_listener(2);
  uint32_t iss;
  int s;

  pbl_test_assert_eq(pbl_net_set_nodelay(l, true), 0);
  s = prv_established(l, &iss);
  pbl_test_assert_eq(pbl_net_send(s, "a", 1U, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(pbl_net_send(s, "b", 1U, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(s_num_tx, 2);
}

PBL_TEST(net_tcp, keepalive_not_while_sending) {
  static const struct pbl_net_keepalive ka = {.idle_s = 1U, .interval_s = 1U, .count = 1U};
  int l = prv_listener(2);
  uint32_t iss;
  int s = prv_established(l, &iss);

  pbl_test_assert_eq(pbl_net_set_keepalive(s, &(struct pbl_net_keepalive){0}), -EINVAL);
  pbl_test_assert_eq(pbl_net_set_keepalive(s, &ka), 0);

  // Data in flight is retransmitted instead
  pbl_test_assert_eq(pbl_net_send(s, "data", 4U, PBL_NO_WAIT), 4);
  s_num_tx = 0;
  prv_tick(1000U);
  for (size_t i = 0U; i < (size_t)s_num_tx; i++) {
    pbl_test_assert_eq(prv_tx(i).len, 4U);
  }

  // Off
  prv_peer(ACK, PEER_ISS + 1U, iss + 5U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net_set_keepalive(s, nullptr), 0);
  s_num_tx = 0;
  prv_tick(5000U);
  pbl_test_assert_eq(s_num_tx, 0);
}

// A router's error for a segment of ours: its IP header and first bytes, after the MTU it could
static void prv_frag_needed(const struct pbl_net_ipv4_addr *from, uint32_t seq, uint16_t mtu) {
  static const struct pbl_net_ipv4_addr router = {{192, 168, 1, 1}};
  uint8_t f[128];
  size_t n = net_test_eth(f, s_our_mac, s_peer_mac, PBL_NET__ETHERTYPE_IPV4);
  uint8_t *ip = &f[n];
  uint8_t *icmp = &ip[IP4_LEN];
  uint8_t *q = &icmp[8];
  size_t ilen = 8U + IP4_LEN + 8U;

  memset(ip, 0, IP4_LEN + ilen);
  ip[0] = 0x45;
  pbl_put_be16((uint16_t)(IP4_LEN + ilen), &ip[2]);
  ip[8] = 64;
  ip[9] = PBL_NET__IP_PROTO_ICMP;
  memcpy(&ip[12], router.b, 4);
  memcpy(&ip[16], s_our_ip.b, 4);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, ip, IP4_LEN)), &ip[10]);

  icmp[0] = 3U;
  icmp[1] = 4U;
  pbl_put_be16(mtu, &icmp[6]);
  q[0] = 0x45;
  pbl_put_be16(1500U, &q[2]);
  q[8] = 63;
  q[9] = PBL_NET__IP_PROTO_TCP;
  memcpy(&q[12], from->b, 4);
  memcpy(&q[16], s_peer_ip.b, 4);
  pbl_put_be16(PORT, &q[IP4_LEN]);
  pbl_put_be16(PEER_PORT, &q[IP4_LEN + 2U]);
  pbl_put_be32(seq, &q[IP4_LEN + 4U]);
  pbl_put_be16(pbl_net__cksum_finish(pbl_net__cksum_add(0U, icmp, ilen)), &icmp[2]);

  net_test_rx(f, n + IP4_LEN + ilen);
}

PBL_TEST(net_tcp, path_mtu) {
  static const uint8_t opts[] = {2, 4, 0x05, 0xB4};
  static uint8_t data[1460];
  int l = prv_listener(2);
  uint32_t iss;
  struct tseg t;
  int s;

  prv_peer_opts(SYN, PEER_ISS, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  iss = prv_last().seq;
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  s = pbl_net_accept(l, nullptr, PBL_NO_WAIT);
  pbl_test_assert(s >= 0);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_send(s, data, sizeof(data), PBL_NO_WAIT), (int)sizeof(data));
  pbl_test_assert_eq(prv_last().len, 1460U);

  // Not believed for a segment not in flight, or not from us
  s_num_tx = 0;
  prv_frag_needed(&s_our_ip, iss + 1461U, 1000U);
  prv_frag_needed(&s_our_ip, iss, 1000U);
  prv_frag_needed(&s_peer_ip, iss + 1U, 1000U);
  pbl_test_assert_eq(s_num_tx, 0);
  pbl_test_assert_eq(s_nif.stats.pmtu_updates, 0U);

  // Sent again at once in segments the path carries
  prv_frag_needed(&s_our_ip, iss + 100U, 1000U);
  pbl_test_assert_eq(s_nif.stats.pmtu_updates, 1U);
  pbl_test_assert_eq(s_num_tx, 2);
  t = prv_tx(0);
  pbl_test_assert_eq(t.seq, iss + 1U);
  pbl_test_assert_eq(t.len, 960U);
  t = prv_tx(1);
  pbl_test_assert_eq(t.seq, iss + 961U);
  pbl_test_assert_eq(t.len, 500U);

  // A larger MTU is not taken, and a claim below the floor is taken as the floor
  prv_peer(ACK, PEER_ISS + 1U, iss + 1461U, 65535U, nullptr, 0U);
  s_num_tx = 0;
  pbl_test_assert_eq(pbl_net_send(s, data, 1000U, PBL_NO_WAIT), 1000);
  pbl_test_assert_eq(prv_last().len, 960U);
  s_num_tx = 0;
  prv_frag_needed(&s_our_ip, iss + 1461U, 1400U);
  pbl_test_assert_eq(s_num_tx, 0);
  prv_frag_needed(&s_our_ip, iss + 1461U, 68U);
  pbl_test_assert_eq(prv_tx(0).len, 552U - 40U);
  pbl_test_assert_eq(s_nif.stats.pmtu_updates, 2U);

  // New connections to the peer start from it
  pbl_test_assert_eq(
      pbl_net__pmtu(&s_nif, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .ipv4 = s_peer_ip}),
      552U);

  // Forgotten after ten minutes
  s_now_ms += 10U * 60U * 1000U;
  pbl_test_assert_eq(
      pbl_net__pmtu(&s_nif, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .ipv4 = s_peer_ip}),
      1500U);
}

PBL_TEST(net_tcp, path_mtu_lowered_by_another) {
  static const uint8_t opts[] = {2, 4, 0x05, 0xB4};
  static uint8_t data[1460];
  const struct pbl_net_sockaddr peer = {.family = PBL_NET_IPV4, .ipv4 = s_peer_ip};
  int l = prv_listener(2);
  uint32_t iss;
  int s;

  prv_peer_opts(SYN, PEER_ISS, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  iss = prv_last().seq;
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  s = pbl_net_accept(l, nullptr, PBL_NO_WAIT);
  pbl_test_assert(s >= 0);
  pbl_test_assert_eq(pbl_net_send(s, data, sizeof(data), PBL_NO_WAIT), (int)sizeof(data));
  pbl_test_assert_eq(prv_last().len, 1460U);

  // The error of a connection that sent after another's lowered the path is taken as well
  pbl_test_assert(pbl_net__pmtu_update(&s_nif, &peer, 1000U));
  s_num_tx = 0;
  prv_frag_needed(&s_our_ip, iss + 100U, 1000U);
  pbl_test_assert_eq(s_num_tx, 2);
  pbl_test_assert_eq(prv_tx(0).len, 960U);
  pbl_test_assert_eq(prv_tx(1).len, 500U);
}

// A connection both ends finished, its socket still open
static int prv_finished(int l) {
  uint32_t iss;
  int s = prv_established(l, &iss);

  prv_peer(FIN | ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  pbl_test_assert_eq(pbl_net_shutdown(s), 0);
  prv_peer(ACK, PEER_ISS + 2U, iss + 2U, 65535U, nullptr, 0U);
  s_num_tx = 0;

  return s;
}

PBL_TEST(net_tcp, finished_socket_not_reused) {
  const struct pbl_net_sockaddr to = {.family = PBL_NET_IPV4, .port = PEER_PORT, .ipv4 = s_peer_ip};
  int l = prv_listener(1);
  int s = prv_finished(l);

  pbl_test_assert_eq(pbl_net_connect(s, &to, PBL_NO_WAIT), -EISCONN);
  pbl_test_assert_eq(pbl_net_listen(s, 1), -EINVAL);
  pbl_test_assert_eq(s_num_tx, 0);
}

PBL_TEST(net_tcp, finished_connection_leaves_port) {
  int l = prv_listener(1);
  int s = prv_finished(l);

  // The listener starts over while the socket of a connection that is over is still open
  pbl_test_assert_eq(pbl_net_close(l), 0);
  l = prv_listener(1);
  pbl_test_assert_eq(pbl_net_close(l), 0);
  pbl_test_assert_eq(pbl_net_close(s), 0);
}

PBL_TEST(net_tcp, small_reads_no_duplicate_acks) {
  static const uint8_t opts[] = {2, 4, 1000U >> 8, 1000U & 0xFF};
  static uint8_t data[1400];
  int l = prv_listener(1);
  uint32_t iss;
  uint8_t c;
  int s;

  s_num_tx = 0;
  prv_peer_opts(SYN, PEER_ISS, 0U, 65535U, opts, sizeof(opts), nullptr, 0U);
  iss = prv_last().seq;
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, nullptr, 0U);
  s = pbl_net_accept(l, nullptr, PBL_NO_WAIT);
  pbl_test_assert(s >= 0);

  // Leaves a window smaller than a segment
  prv_peer(ACK, PEER_ISS + 1U, iss + 1U, 65535U, data, sizeof(data));
  prv_tick(200U);
  pbl_test_assert_eq(prv_last().wnd, 2048U - sizeof(data));

  // Told of once it grows by a segment, not with each read
  s_num_tx = 0;
  for (size_t i = 0U; i < sizeof(data); i++) {
    pbl_test_assert_eq(pbl_net_recv(s, &c, 1U, PBL_NO_WAIT), 1);
  }
  pbl_test_assert_eq(s_num_tx, 1);
  pbl_test_assert_eq(prv_last().wnd, 1648U);
}
