/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"
#include "rate.h"
#include "rd.h"

#include <errno.h>
#include <string.h>

#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

// TCP (RFC 9293), with what makes it hold up off a trusted network: sequence numbers no one off
// the path can guess (RFC 6528), challenge ACKs against blind resets and injections (RFC 5961),
// SYN cookies once handshakes fill a listener (RFC 4987), and bounded state everywhere: a fixed
// table of connections, fixed buffers, a few ranges of out-of-order data, and lifetimes for peers
// that stop answering or never open their window. Window scaling (RFC 7323) is taken from the peer;
// ours stays 0, the buffers being smaller than 64 KiB. Timestamps and SACK are not used. Idle
// connections are probed if asked (RFC 1122 4.2.3.6), as below the window.

#define HDR_LEN 20U

#define FIN 0x01U
#define SYN 0x02U
#define RST 0x04U
#define PSH 0x08U
#define ACK 0x10U

#define OPT_END 0U
#define OPT_NOP 1U
#define OPT_MSS 2U
#define OPT_WS  3U

#define MSS_DEFAULT_IPV4 536U
#define MSS_DEFAULT_IPV6 1220U
#define WSCALE_MAX       14U

#define RTO_INIT_MS  1000U
#define RTO_MIN_MS   250U
#define RTO_MAX_MS   60000U
#define DELACK_MS    100U
#define TIMEWAIT_MS  60000U
#define FIN_WAIT_MS  60000U
#define PERSIST_MS   120000U
#define SYN_RETRIES  5U
#define DATA_RETRIES 8U

#define PORT_DYNAMIC_FIRST 49152U
#define PORT_DYNAMIC_COUNT 16384U

// Answers to segments no connection takes, and challenge ACKs, at a bounded rate
#define RST_PER_S       50U
#define RST_BURST       20U
#define CHALLENGE_PER_S 10U
#define CHALLENGE_BURST 5U

// SYN cookies: 5 bits of a 64 s counter, 3 of the MSS, 24 of the keyed hash
#define COOKIE_PERIOD_MS 64000U

#define SEQ_LT(a, b)  ((int32_t)((a) - (b)) < 0)
#define SEQ_LEQ(a, b) ((int32_t)((a) - (b)) <= 0)
#define SEQ_GT(a, b)  ((int32_t)((a) - (b)) > 0)
#define SEQ_GEQ(a, b) ((int32_t)((a) - (b)) >= 0)

static_assert(CONFIG_NET_TCP_RX_BYTES <= 65535, "window scale of 0");

struct pbl_net__tcp_conn pbl_net__tcp_conns[CONFIG_NET_TCP_CONNS];

static struct pbl_net__rate s_rst_rate;
static struct pbl_net__rate s_challenge_rate;

static const uint16_t s_cookie_mss[] = {536U, 1220U, 1440U, 1460U};

// A segment as it came in
struct seg {
  struct pbl_net_sockaddr src;
  struct pbl_net_sockaddr dst;
  uint32_t seq;
  uint32_t ack;
  uint8_t flags;
  uint16_t wnd;
  const uint8_t *data;
  size_t len;
  // From the options of a SYN: 0 and -1 without
  uint16_t mss;
  int8_t wscale;
};

static void prv_finish(struct pbl_net__tcp_conn *c, int err);

static uint64_t prv_now(void) {
  return pbl_net__now_ms();
}

static int prv_index(const struct pbl_net__tcp_conn *c) {
  return (int)(c - pbl_net__tcp_conns);
}

static void prv_event(const struct pbl_net__tcp_conn *c) {
  if (c->fd >= 0) {
    pbl_net__sock_event(c->fd);
  } else if (c->listener >= 0 && pbl_net__tcp_conns[c->listener].fd >= 0) {
    pbl_net__sock_event(pbl_net__tcp_conns[c->listener].fd);
  }
}

static void prv_arm(uint64_t *timer, uint32_t ms) {
  *timer = prv_now() + ms;
  pbl_net__tcp_kick();
}

static bool prv_synchronized(const struct pbl_net__tcp_conn *c) {
  return c->state >= PBL_NET__TCP_ESTABLISHED;
}

static bool prv_addr_any(const struct pbl_net_sockaddr *a) {
  static const uint8_t zero[PBL_NET__IPV6_ADDR_LEN];

  return a->family == PBL_NET_IPV4 ? memcmp(a->ipv4.b, zero, sizeof(a->ipv4.b)) == 0
                                   : memcmp(a->ipv6.b, zero, sizeof(a->ipv6.b)) == 0;
}

static bool prv_addr_eq(const struct pbl_net_sockaddr *a, const struct pbl_net_sockaddr *b) {
  return a->family == PBL_NET_IPV4 ? memcmp(a->ipv4.b, b->ipv4.b, sizeof(a->ipv4.b)) == 0
                                   : pbl_net__ipv6_eq(&a->ipv6, &b->ipv6);
}

// The interface of a connection: the one its first segment came on or left from
static struct pbl_net__if *prv_if(const struct pbl_net__tcp_conn *c) {
  return pbl_net__if_get(c->ifindex);
}

// The most data a segment carries on the link
static uint16_t prv_link_mss(const struct pbl_net__if *nif, uint8_t family) {
  return family == PBL_NET_IPV4 ? (uint16_t)(nif->mtu - PBL_NET__IPV4_HDR_LEN - HDR_LEN)
                                : (uint16_t)(nif->ipv6_mtu - PBL_NET__IPV6_HDR_LEN - HDR_LEN);
}

// The most data a segment to @p dst carries on its path
static uint16_t prv_path_mss(const struct pbl_net__if *nif, const struct pbl_net_sockaddr *dst) {
  return (uint16_t)(pbl_net__pmtu(nif, dst) - HDR_LEN -
                    (dst->family == PBL_NET_IPV4 ? PBL_NET__IPV4_HDR_LEN : PBL_NET__IPV6_HDR_LEN));
}

/* Sequence numbers */

struct tuple {
  uint8_t family;
  uint8_t pad;
  uint16_t lport;
  uint16_t rport;
  uint8_t laddr[PBL_NET__IPV6_ADDR_LEN];
  uint8_t raddr[PBL_NET__IPV6_ADDR_LEN];
  uint32_t extra[2];
};

static uint32_t prv_hash(const struct pbl_net_sockaddr *local,
                         const struct pbl_net_sockaddr *remote, uint32_t a, uint32_t b) {
  struct tuple t;

  memset(&t, 0, sizeof(t));
  t.family = local->family;
  t.lport = local->port;
  t.rport = remote->port;
  memcpy(t.laddr, local->family == PBL_NET_IPV4 ? local->ipv4.b : local->ipv6.b,
         local->family == PBL_NET_IPV4 ? 4U : 16U);
  memcpy(t.raddr, remote->family == PBL_NET_IPV4 ? remote->ipv4.b : remote->ipv6.b,
         remote->family == PBL_NET_IPV4 ? 4U : 16U);
  t.extra[0] = a;
  t.extra[1] = b;

  return (uint32_t)pbl_net__keyed_hash(&t, sizeof(t));
}

// A keyed hash of the connection, moving on with a 4 us clock (RFC 6528)
static uint32_t prv_isn(const struct pbl_net_sockaddr *local,
                        const struct pbl_net_sockaddr *remote) {
  return prv_hash(local, remote, 0U, 0U) + (uint32_t)(prv_now() * 250U);
}

static uint32_t prv_cookie(const struct pbl_net_sockaddr *local,
                           const struct pbl_net_sockaddr *remote, uint32_t t, uint32_t mss_idx,
                           uint32_t irs) {
  return ((t & 0x1FU) << 27) | (mss_idx << 24) |
         (prv_hash(local, remote, t << 3 | mss_idx, irs) & 0xFFFFFFU);
}

/* Output */

// Builds and sends one segment of @p c, or a reset without one: data from the send buffer at
// @p off, a SYN with its options
static int prv_xmit(struct pbl_net__if *nif, const struct pbl_net_sockaddr *src,
                    const struct pbl_net_sockaddr *dst, uint32_t seq, uint32_t ack, uint8_t flags,
                    uint16_t wnd, uint16_t mss, bool wscale, const struct pbl_net__tcp_conn *c,
                    size_t off, size_t len) {
  size_t opt_len = (flags & SYN) != 0U ? (wscale ? 8U : 4U) : 0U;
  struct pbl_net__buf *b;
  uint8_t *p;

  b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  if (b == nullptr) {
    nif->stats.tx_dropped++;
    return -ENOBUFS;
  }

  p = pbl_net__buf_put(b, HDR_LEN + opt_len + len);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return -EMSGSIZE;
  }

  memset(p, 0, HDR_LEN + opt_len);
  pbl_put_be16(src->port, &p[0]);
  pbl_put_be16(dst->port, &p[2]);
  pbl_put_be32(seq, &p[4]);
  pbl_put_be32((flags & ACK) != 0U ? ack : 0U, &p[8]);
  p[12] = (uint8_t)(((HDR_LEN + opt_len) / 4U) << 4);
  p[13] = flags;
  pbl_put_be16(wnd, &p[14]);

  if (opt_len != 0U) {
    p[20] = OPT_MSS;
    p[21] = 4U;
    pbl_put_be16(mss, &p[22]);
    if (wscale) {
      p[24] = OPT_NOP;
      p[25] = OPT_WS;
      p[26] = 3U;
      p[27] = 0U;
    }
  }

  if (len != 0U) {
    size_t at = (c->tx_head + off) % sizeof(c->tx);
    size_t first = PBL_MIN(len, sizeof(c->tx) - at);

    memcpy(&p[HDR_LEN + opt_len], &c->tx[at], first);
    memcpy(&p[HDR_LEN + opt_len + first], c->tx, len - first);
  }

  if (!pbl_net__tx_csum(nif, b)) {
    size_t total = HDR_LEN + opt_len + len;
    uint16_t sum =
        src->family == PBL_NET_IPV4
            ? pbl_net__ipv4_cksum(&src->ipv4, &dst->ipv4, PBL_NET__IP_PROTO_TCP, p, total)
            : pbl_net__ipv6_cksum(&src->ipv6, &dst->ipv6, PBL_NET__IP_PROTO_TCP, p, total);

    pbl_put_be16(sum, &p[16]);
  }

  if (src->family == PBL_NET_IPV4) {
    return pbl_net__ipv4_output(nif, b, PBL_NET__IP_PROTO_TCP, &src->ipv4, &dst->ipv4);
  }

  return pbl_net__ipv6_output(nif, b, PBL_NET__IP_PROTO_TCP, &src->ipv6, &dst->ipv6, 0U, nullptr);
}

// The window to advertise, never pulling back the right edge, and moving it on only by a whole
// segment or half the buffer, against silly windows (RFC 1122)
static uint16_t prv_rcv_wnd(struct pbl_net__tcp_conn *c) {
  uint32_t free = (uint32_t)(sizeof(c->rx) - c->rx_len);
  uint32_t adv = c->rcv_adv - c->rcv_nxt;

  if (SEQ_LT(c->rcv_adv, c->rcv_nxt)) {
    adv = 0U;
  }

  if (free > adv && (free - adv >= c->mss || free - adv >= sizeof(c->rx) / 2U)) {
    adv = free;
  }

  c->rcv_adv = c->rcv_nxt + adv;

  return (uint16_t)adv;
}

static void prv_send(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c, uint32_t seq,
                     uint8_t flags, size_t off, size_t len) {
  uint16_t wnd = prv_rcv_wnd(c);

  (void)prv_xmit(nif, &c->local, &c->remote, seq, c->rcv_nxt, flags, wnd,
                 prv_link_mss(nif, c->family), c->wscale_ok, c, off, len);

  if ((flags & ACK) != 0U) {
    c->ack_now = false;
    c->unacked_segs = 0U;
    c->delack_at = 0U;
  }
}

static void prv_send_syn(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c) {
  uint8_t flags = c->state == PBL_NET__TCP_SYN_RCVD ? (SYN | ACK) : SYN;

  prv_send(nif, c, c->iss, flags, 0U, 0U);
  if (c->rto_at == 0U) {
    prv_arm(&c->rto_at, c->rto_ms);
  }
}

static void prv_challenge_ack(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c) {
  if (pbl_net__rate_take(&s_challenge_rate, CHALLENGE_PER_S, CHALLENGE_BURST)) {
    prv_send(nif, c, c->snd_nxt, ACK, 0U, 0U);
  }
}

// A reset for a segment no connection takes (RFC 9293 3.10.7.1)
static void prv_reset_for(struct pbl_net__if *nif, const struct seg *s) {
  size_t seg_len = s->len + ((s->flags & SYN) != 0U ? 1U : 0U) + ((s->flags & FIN) != 0U ? 1U : 0U);

  if ((s->flags & RST) != 0U || !pbl_net__rate_take(&s_rst_rate, RST_PER_S, RST_BURST)) {
    return;
  }

  if ((s->flags & ACK) != 0U) {
    (void)prv_xmit(nif, &s->dst, &s->src, s->ack, 0U, RST, 0U, 0U, false, nullptr, 0U, 0U);
  } else {
    (void)prv_xmit(nif, &s->dst, &s->src, 0U, s->seq + (uint32_t)seg_len, RST | ACK, 0U, 0U, false,
                   nullptr, 0U, 0U);
  }
}

// Sends what the windows let through: data by whole segments unless it is the last of it
// (Nagle) or the connection does not wait for that, the FIN after it, or an ACK owed. @p force
// sends a small segment anyway.
static void prv_push(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c, bool force) {
  if (!prv_synchronized(c) || c->state == PBL_NET__TCP_TIME_WAIT) {
    return;
  }

  for (;;) {
    uint32_t flight = c->snd_nxt - c->snd_una;
    size_t avail = c->tx_len > flight ? c->tx_len - flight : 0U;
    uint32_t wnd = PBL_MIN(c->snd_wnd, c->cwnd);
    uint32_t usable = wnd > flight ? wnd - flight : 0U;
    size_t len = PBL_MIN(PBL_MIN(avail, (size_t)usable), (size_t)c->mss);
    // The FIN goes after the data, and again where it was if that is sent again
    bool fin = c->fin_queued && len == avail &&
               (!c->fin_sent || c->snd_nxt + (uint32_t)len + 1U == c->snd_max);
    uint8_t flags = ACK;

    // Against silly windows and small segments (RFC 1122, Nagle): a full segment, half the
    // largest window the peer offered, or the last of the data with nothing in flight. Data sent
    // before goes again as it is.
    if (!force && SEQ_GEQ(c->snd_nxt, c->snd_max) && len != 0U && len < c->mss &&
        len < c->max_snd_wnd / 2U &&
        (len < avail || (flight != 0U && !c->fin_queued && !c->nodelay))) {
      len = 0U;
      fin = false;
    }

    if (len == 0U && !fin) {
      // Data held with nothing in flight: no ACK will bring the window, the persist timer does
      if (avail != 0U && flight == 0U && c->persist_at == 0U) {
        c->persist_until = prv_now() + PERSIST_MS;
        prv_arm(&c->persist_at, c->rto_ms);
      }
      if (c->ack_now) {
        prv_send(nif, c, c->snd_nxt, ACK, 0U, 0U);
      }
      return;
    }

    if (fin) {
      flags |= FIN;
    }
    if (len != 0U && len == avail) {
      flags |= PSH;
    }

    prv_send(nif, c, c->snd_nxt, flags, flight, len);

    if (!c->rtt_timing && len != 0U && c->snd_nxt == c->snd_max) {
      c->rtt_timing = true;
      c->rtt_seq = c->snd_nxt + (uint32_t)len;
      c->rtt_start_ms = prv_now();
    }

    c->snd_nxt += (uint32_t)len + (fin ? 1U : 0U);
    if (SEQ_GT(c->snd_nxt, c->snd_max)) {
      c->snd_max = c->snd_nxt;
    }

    c->persist_at = 0U;

    if (fin && !c->fin_sent) {
      c->fin_sent = true;
      if (c->state == PBL_NET__TCP_ESTABLISHED) {
        c->state = PBL_NET__TCP_FIN_WAIT_1;
      } else if (c->state == PBL_NET__TCP_CLOSE_WAIT) {
        c->state = PBL_NET__TCP_LAST_ACK;
      }
    }

    if (c->rto_at == 0U) {
      prv_arm(&c->rto_at, c->rto_ms);
    }

    if (fin) {
      return;
    }
    force = false;
  }
}

static void prv_output(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c) {
  prv_push(nif, c, false);
}

/* Receive buffer */

static void prv_rx_write(struct pbl_net__tcp_conn *c, size_t off, const uint8_t *data, size_t len) {
  size_t at = (c->rx_head + c->rx_len + off) % sizeof(c->rx);
  size_t first = PBL_MIN(len, sizeof(c->rx) - at);

  memcpy(&c->rx[at], data, first);
  memcpy(c->rx, &data[first], len - first);
}

// Data in order moves rcv_nxt on, and with it the out-of-order ranges it reaches
static void prv_rx_advance(struct pbl_net__tcp_conn *c, uint32_t n) {
  size_t keep = 0U;

  c->rx_len += n;
  c->rcv_nxt += n;

  for (size_t i = 0U; i < c->num_ooo; i++) {
    struct pbl_net__tcp_range r = c->ooo[i];

    r.start = r.start > n ? r.start - n : 0U;
    r.end = r.end > n ? r.end - n : 0U;
    if (r.end != 0U) {
      c->ooo[keep++] = r;
    }
  }
  c->num_ooo = (uint8_t)keep;

  if (c->num_ooo != 0U && c->ooo[0].start == 0U) {
    uint32_t more = c->ooo[0].end;

    memmove(c->ooo, &c->ooo[1], (c->num_ooo - 1U) * sizeof(c->ooo[0]));
    c->num_ooo--;
    prv_rx_advance(c, more);
  }
}

// Records [start, end) past rcv_nxt, merged with the ranges it touches, kept sorted. Returns
// false without room for one more range.
static bool prv_ooo_add(struct pbl_net__tcp_conn *c, uint32_t start, uint32_t end) {
  struct pbl_net__tcp_range merged = {start, end};
  struct pbl_net__tcp_range out[PBL_NET__TCP_HOLES + 1U];
  size_t n = 0U;
  bool placed = false;

  for (size_t i = 0U; i < c->num_ooo; i++) {
    const struct pbl_net__tcp_range *r = &c->ooo[i];

    if (r->end < merged.start) {
      out[n++] = *r;
    } else if (r->start > merged.end) {
      if (!placed) {
        out[n++] = merged;
        placed = true;
      }
      out[n++] = *r;
    } else {
      merged.start = PBL_MIN(merged.start, r->start);
      merged.end = PBL_MAX(merged.end, r->end);
    }
  }
  if (!placed) {
    out[n++] = merged;
  }

  if (n > PBL_NET__TCP_HOLES) {
    return false;
  }

  memcpy(c->ooo, out, n * sizeof(out[0]));
  c->num_ooo = (uint8_t)n;

  return true;
}

// Takes the data of an acceptable segment, trimmed to the window: returns whether it took the FIN
static bool prv_rx_data(struct pbl_net__tcp_conn *c, uint32_t seq, const uint8_t *data, size_t len,
                        bool fin) {
  uint32_t off = seq - c->rcv_nxt;
  size_t room = sizeof(c->rx) - c->rx_len;

  if (off >= room) {
    return false;
  }

  if (len > room - off) {
    len = room - off;
    fin = false;
  }

  if (off == 0U) {
    // Filling a gap is told at once too (RFC 5681)
    if (c->num_ooo != 0U) {
      c->ack_now = true;
    }
    prv_rx_write(c, 0U, data, len);
    prv_rx_advance(c, (uint32_t)len);
  } else if (len != 0U) {
    if (!prv_ooo_add(c, off, off + (uint32_t)len)) {
      return false;
    }
    prv_rx_write(c, off, data, len);
    // A gap: the sender learns of it at once (RFC 5681)
    c->ack_now = true;
    return false;
  }

  if (fin && c->num_ooo == 0U && seq + (uint32_t)len == c->rcv_nxt) {
    c->rcv_nxt++;
    c->fin_received = true;
    return true;
  }

  return false;
}

/* Connections */

static void prv_free(struct pbl_net__tcp_conn *c) {
  memset(c, 0, sizeof(*c));
  c->fd = -1;
  c->listener = -1;
}

static struct pbl_net__tcp_conn *prv_alloc(void) {
  struct pbl_net__tcp_conn *oldest = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    if (c->state == PBL_NET__TCP_FREE) {
      prv_free(c);
      return c;
    }
    if (c->state == PBL_NET__TCP_TIME_WAIT && c->fd < 0 &&
        (oldest == nullptr || c->timewait_at < oldest->timewait_at)) {
      oldest = c;
    }
  }

  // Under pressure, the connection longest in TIME_WAIT goes
  if (oldest != nullptr) {
    prv_free(oldest);
  }

  return oldest;
}

static void prv_ka_arm(struct pbl_net__tcp_conn *c) {
  c->ka_probes = 0U;
  if (c->ka_idle_s != 0U) {
    c->ka_at = prv_now() + c->ka_idle_s * 1000U;
  }
}

static void prv_init_conn(struct pbl_net__tcp_conn *c, const struct pbl_net__if *nif) {
  c->mss = c->family == PBL_NET_IPV4 ? MSS_DEFAULT_IPV4 : MSS_DEFAULT_IPV6;
  c->rto_ms = RTO_INIT_MS;
  c->ssthresh = UINT32_MAX;
  c->ifindex = nif->index;
  if (c->listener >= 0) {
    const struct pbl_net__tcp_conn *l = &pbl_net__tcp_conns[c->listener];

    c->ka_idle_s = l->ka_idle_s;
    c->ka_interval_s = l->ka_interval_s;
    c->ka_count = l->ka_count;
    c->nodelay = l->nodelay;
  }
  prv_ka_arm(c);
}

// Takes the MSS and window scale of the peer's SYN, and starts the congestion window (RFC 5681)
static void prv_take_syn(const struct pbl_net__if *nif, struct pbl_net__tcp_conn *c,
                         const struct seg *s) {
  uint16_t link = prv_path_mss(nif, &c->remote);

  if (s->mss != 0U) {
    c->mss = s->mss;
  }
  c->mss = PBL_MIN(c->mss, link);
  if (c->mss < 64U) {
    c->mss = 64U;
  }

  c->wscale_ok = s->wscale >= 0;
  c->snd_wscale = c->wscale_ok ? (uint8_t)PBL_MIN((unsigned)s->wscale, WSCALE_MAX) : 0U;

  c->cwnd = PBL_MIN(4U * c->mss, PBL_MAX(2U * c->mss, 4380U));
}

// The connection ends: its socket sees @p err, or it goes if no socket has it
static void prv_finish(struct pbl_net__tcp_conn *c, int err) {
  if (c->fd < 0) {
    prv_free(c);
    return;
  }

  c->state = PBL_NET__TCP_CLOSED;
  c->err = (int8_t)err;
  c->rto_at = 0U;
  c->delack_at = 0U;
  c->persist_at = 0U;
  c->timewait_at = 0U;
  c->ka_at = 0U;
  prv_event(c);
}

static void prv_abort(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c, int err) {
  if (prv_synchronized(c) || c->state == PBL_NET__TCP_SYN_RCVD) {
    prv_send(nif, c, c->snd_nxt, RST | ACK, 0U, 0U);
  }
  prv_finish(c, err);
}

static void prv_time_wait(struct pbl_net__tcp_conn *c) {
  c->state = PBL_NET__TCP_TIME_WAIT;
  c->rto_at = 0U;
  c->persist_at = 0U;
  c->ka_at = 0U;
  prv_arm(&c->timewait_at, TIMEWAIT_MS);
}

// Connections of @p listener not accepted yet, or only those done with their handshake
static size_t prv_children(int listener, bool established) {
  size_t n = 0U;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    const struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    n += c->state != PBL_NET__TCP_FREE && c->listener == listener &&
         (!established || prv_synchronized(c));
  }

  return n;
}

// The listener's child that has waited longest for the end of its handshake: retried most, then
// due first
static struct pbl_net__tcp_conn *prv_oldest_half_open(int listener) {
  struct pbl_net__tcp_conn *oldest = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    if (c->state == PBL_NET__TCP_SYN_RCVD && c->listener == listener &&
        (oldest == nullptr || c->retries > oldest->retries ||
         (c->retries == oldest->retries && c->rto_at < oldest->rto_at))) {
      oldest = c;
    }
  }

  return oldest;
}

/* Input */

static struct pbl_net__tcp_conn *prv_lookup(const struct pbl_net__if *nif, const struct seg *s,
                                            struct pbl_net__tcp_conn **listener) {
  *listener = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    if (c->state <= PBL_NET__TCP_CLOSED || c->family != s->dst.family ||
        c->local.port != s->dst.port) {
      continue;
    }

    if (c->state == PBL_NET__TCP_LISTEN) {
      if ((prv_addr_any(&c->local) || prv_addr_eq(&c->local, &s->dst)) &&
          (!c->if_bound || c->ifindex == nif->index)) {
        *listener = c;
      }
      continue;
    }

    if (c->remote.port == s->src.port && prv_addr_eq(&c->remote, &s->src) &&
        prv_addr_eq(&c->local, &s->dst)) {
      return c;
    }
  }

  return nullptr;
}

static bool prv_parse_options(const uint8_t *p, size_t len, struct seg *s) {
  size_t i = 0U;

  while (i < len) {
    uint8_t kind = p[i];
    uint8_t olen;

    if (kind == OPT_END) {
      break;
    }
    if (kind == OPT_NOP) {
      i++;
      continue;
    }
    if (i + 1U >= len) {
      return false;
    }
    olen = p[i + 1U];
    if (olen < 2U || olen > len - i) {
      return false;
    }
    if (kind == OPT_MSS && olen == 4U) {
      s->mss = pbl_get_be16(&p[i + 2U]);
    } else if (kind == OPT_WS && olen == 3U) {
      s->wscale = (int8_t)PBL_MIN(p[i + 2U], WSCALE_MAX);
    }
    i += olen;
  }

  return true;
}

// Returns false without a free connection
static bool prv_new_child(struct pbl_net__if *nif, struct pbl_net__tcp_conn *l,
                          const struct seg *s) {
  struct pbl_net__tcp_conn *c = prv_alloc();

  if (c == nullptr) {
    return false;
  }

  c->family = l->family;
  c->listener = (int8_t)prv_index(l);
  c->local = s->dst;
  c->remote = s->src;
  prv_init_conn(c, nif);
  prv_take_syn(nif, c, s);
  c->irs = s->seq;
  c->rcv_nxt = s->seq + 1U;
  c->rcv_adv = c->rcv_nxt;
  c->iss = prv_isn(&c->local, &c->remote);
  c->snd_una = c->iss;
  c->snd_nxt = c->iss + 1U;
  c->snd_max = c->snd_nxt;
  c->snd_wnd = s->wnd;
  c->state = PBL_NET__TCP_SYN_RCVD;

  prv_send_syn(nif, c);

  return true;
}

static void prv_cookie_syn_ack(struct pbl_net__if *nif, const struct seg *s) {
  uint16_t mss =
      s->mss != 0U ? s->mss : (s->dst.family == PBL_NET_IPV4 ? MSS_DEFAULT_IPV4 : MSS_DEFAULT_IPV6);
  uint32_t t = (uint32_t)(prv_now() / COOKIE_PERIOD_MS);
  uint32_t idx = 0U;

  // A peer asking for less than any MSS a cookie holds goes unanswered
  if (mss < s_cookie_mss[0]) {
    return;
  }

  for (uint32_t i = 0U; i < PBL_ARRAY_SIZE(s_cookie_mss); i++) {
    if (s_cookie_mss[i] <= mss) {
      idx = i;
    }
  }

  if (!pbl_net__rate_take(&s_rst_rate, RST_PER_S, RST_BURST)) {
    return;
  }

  (void)prv_xmit(nif, &s->dst, &s->src, prv_cookie(&s->dst, &s->src, t, idx, s->seq), s->seq + 1U,
                 SYN | ACK, (uint16_t)PBL_MIN(CONFIG_NET_TCP_RX_BYTES, 65535U),
                 prv_link_mss(nif, s->dst.family), false, nullptr, 0U, 0U);
}

// An ACK to a listener: the end of a handshake answered with a cookie, if the cookie is right.
// Without room for it, @p full is set: the peer sends the ACK again, or data, later.
static struct pbl_net__tcp_conn *prv_cookie_ack(struct pbl_net__if *nif,
                                                struct pbl_net__tcp_conn *l, const struct seg *s,
                                                bool *full) {
  uint32_t cookie = s->ack - 1U;
  uint32_t now_t = (uint32_t)(prv_now() / COOKIE_PERIOD_MS);
  uint32_t idx = (cookie >> 24) & 0x7U;
  struct pbl_net__tcp_conn *c;
  bool valid = false;

  if (idx >= PBL_ARRAY_SIZE(s_cookie_mss)) {
    return nullptr;
  }

  for (uint32_t back = 0U; back < 2U && !valid; back++) {
    uint32_t t = now_t - back;

    valid =
        (t & 0x1FU) == cookie >> 27 && prv_cookie(&s->dst, &s->src, t, idx, s->seq - 1U) == cookie;
  }

  if (!valid) {
    return nullptr;
  }

  // Handshakes in progress don't count: cookies are sent when those fill the backlog
  if (prv_children(prv_index(l), true) >= l->backlog) {
    *full = true;
    return nullptr;
  }

  // A handshake proven complete is worth more than one half open: the oldest of those goes
  c = prv_alloc();
  if (c == nullptr) {
    c = prv_oldest_half_open(prv_index(l));
    if (c == nullptr) {
      *full = true;
      return nullptr;
    }
    prv_free(c);
  }

  c->family = l->family;
  c->listener = (int8_t)prv_index(l);
  c->local = s->dst;
  c->remote = s->src;
  prv_init_conn(c, nif);
  c->mss = PBL_MIN(s_cookie_mss[idx], prv_path_mss(nif, &c->remote));
  c->cwnd = PBL_MIN(4U * c->mss, PBL_MAX(2U * c->mss, 4380U));
  c->irs = s->seq - 1U;
  c->rcv_nxt = s->seq;
  // The window the SYN-ACK advertised
  c->rcv_adv = c->rcv_nxt + PBL_MIN(sizeof(c->rx), 65535U);
  c->iss = cookie;
  c->snd_una = s->ack;
  c->snd_nxt = s->ack;
  c->snd_max = s->ack;
  c->snd_wnd = s->wnd;
  c->max_snd_wnd = c->snd_wnd;
  c->snd_wl1 = s->seq;
  c->snd_wl2 = s->ack;
  c->state = PBL_NET__TCP_ESTABLISHED;
  prv_event(c);

  return c;
}

static void prv_syn_sent(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c,
                         const struct seg *s) {
  bool ack_ok = (s->flags & ACK) != 0U && SEQ_GT(s->ack, c->iss) && SEQ_LEQ(s->ack, c->snd_max);

  if ((s->flags & ACK) != 0U && !ack_ok) {
    prv_reset_for(nif, s);
    return;
  }

  if ((s->flags & RST) != 0U) {
    if (ack_ok) {
      prv_finish(c, -ECONNREFUSED);
    }
    return;
  }

  if ((s->flags & SYN) == 0U) {
    return;
  }

  prv_take_syn(nif, c, s);
  c->irs = s->seq;
  c->rcv_nxt = s->seq + 1U;
  c->rcv_adv = c->rcv_nxt;

  if (!ack_ok) {
    // Both ends opened at once
    c->state = PBL_NET__TCP_SYN_RCVD;
    c->snd_wnd = s->wnd;
    c->rto_at = 0U;
    prv_send_syn(nif, c);
    return;
  }

  c->snd_una = s->ack;
  c->snd_wnd = s->wnd;
  c->max_snd_wnd = c->snd_wnd;
  c->snd_wl1 = s->seq;
  c->snd_wl2 = s->ack;
  c->state = PBL_NET__TCP_ESTABLISHED;
  c->rto_at = 0U;
  c->retries = 0U;
  c->ack_now = true;
  prv_event(c);
  prv_output(nif, c);
}

static void prv_rtt_sample(struct pbl_net__tcp_conn *c, uint32_t r) {
  if (c->srtt_ms == 0U) {
    c->srtt_ms = r;
    c->rttvar_ms = r / 2U;
  } else {
    uint32_t diff = c->srtt_ms > r ? c->srtt_ms - r : r - c->srtt_ms;

    c->rttvar_ms = (3U * c->rttvar_ms + diff) / 4U;
    c->srtt_ms = (7U * c->srtt_ms + r) / 8U;
  }

  c->rto_ms = c->srtt_ms + PBL_MAX(100U, 4U * c->rttvar_ms);
  c->rto_ms = PBL_MAX(c->rto_ms, RTO_MIN_MS);
  c->rto_ms = PBL_MIN(c->rto_ms, RTO_MAX_MS);
}

static void prv_retransmit_first(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c) {
  size_t len = PBL_MIN(c->tx_len, (size_t)c->mss);
  uint8_t flags = ACK;

  if (len == c->tx_len && c->fin_sent) {
    flags |= FIN;
  }
  prv_send(nif, c, c->snd_una, flags, 0U, len);
}

// An acceptable ACK of new data: the buffer frees, the clock and the window move (RFC 5681,
// RFC 6582)
static void prv_new_ack(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c, uint32_t ack) {
  uint32_t acked = ack - c->snd_una;
  uint32_t data = PBL_MIN(acked, (uint32_t)c->tx_len);

  c->tx_head = (c->tx_head + data) % sizeof(c->tx);
  c->tx_len -= data;
  c->snd_una = ack;
  if (SEQ_LT(c->snd_nxt, c->snd_una)) {
    c->snd_nxt = c->snd_una;
  }

  if (c->rtt_timing && SEQ_GEQ(ack, c->rtt_seq)) {
    c->rtt_timing = false;
    prv_rtt_sample(c, (uint32_t)(prv_now() - c->rtt_start_ms));
  }
  c->retries = 0U;

  if (c->in_recovery) {
    if (SEQ_GEQ(ack, c->recover)) {
      c->in_recovery = false;
      c->cwnd = c->ssthresh;
    } else {
      // A partial ACK: the next hole goes out at once
      prv_retransmit_first(nif, c);
      c->cwnd = c->cwnd > data ? c->cwnd - data + c->mss : c->mss;
    }
  } else if (c->cwnd < c->ssthresh) {
    c->cwnd += PBL_MIN(data, (uint32_t)c->mss);
  } else {
    c->cwnd += PBL_MAX(1U, (uint32_t)c->mss * c->mss / c->cwnd);
  }
  c->dupacks = 0U;

  c->rto_at = 0U;
  if (c->snd_una != c->snd_max) {
    prv_arm(&c->rto_at, c->rto_ms);
  }

  if (data != 0U) {
    prv_event(c);
  }
}

static void prv_dup_ack(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c) {
  uint32_t flight = c->snd_max - c->snd_una;

  if (flight == 0U) {
    return;
  }

  if (c->in_recovery) {
    c->cwnd += c->mss;
    return;
  }

  if (++c->dupacks == 3U) {
    c->ssthresh = PBL_MAX(flight / 2U, 2U * c->mss);
    c->recover = c->snd_max;
    c->in_recovery = true;
    c->rtt_timing = false;
    prv_retransmit_first(nif, c);
    c->cwnd = c->ssthresh + 3U * c->mss;
  }
}

// RFC 9293 3.10.7.4, with the checks of RFC 5961
static void prv_process(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c, struct seg *s) {
  uint32_t wnd = SEQ_GT(c->rcv_adv, c->rcv_nxt) ? c->rcv_adv - c->rcv_nxt : 0U;
  uint32_t seg_len =
      (uint32_t)s->len + ((s->flags & SYN) != 0U ? 1U : 0U) + ((s->flags & FIN) != 0U ? 1U : 0U);
  bool fin = (s->flags & FIN) != 0U;
  bool acceptable;

  if (seg_len == 0U) {
    acceptable = wnd == 0U ? s->seq == c->rcv_nxt
                           : SEQ_GEQ(s->seq, c->rcv_nxt) && SEQ_LT(s->seq, c->rcv_nxt + wnd);
  } else {
    acceptable = wnd != 0U && ((SEQ_GEQ(s->seq, c->rcv_nxt) && SEQ_LT(s->seq, c->rcv_nxt + wnd)) ||
                               (SEQ_GEQ(s->seq + seg_len - 1U, c->rcv_nxt) &&
                                SEQ_LT(s->seq + seg_len - 1U, c->rcv_nxt + wnd)));
  }

  if (!acceptable) {
    if ((s->flags & RST) == 0U) {
      c->ack_now = true;
      prv_output(nif, c);
      if (c->ack_now) {
        prv_send(nif, c, c->snd_nxt, ACK, 0U, 0U);
      }
      if (c->state == PBL_NET__TCP_TIME_WAIT) {
        prv_arm(&c->timewait_at, TIMEWAIT_MS);
      }
    }
    return;
  }

  // The peer is there
  if (c->ka_at != 0U) {
    prv_ka_arm(c);
  }

  // A reset counts only exactly at rcv_nxt; anywhere else in the window it is challenged
  if ((s->flags & RST) != 0U) {
    if (s->seq != c->rcv_nxt) {
      prv_challenge_ack(nif, c);
    } else if (c->state == PBL_NET__TCP_SYN_RCVD && c->listener >= 0) {
      prv_free(c);
    } else {
      prv_finish(c, c->state == PBL_NET__TCP_SYN_RCVD ? -ECONNREFUSED : -ECONNRESET);
    }
    return;
  }

  if ((s->flags & SYN) != 0U) {
    prv_challenge_ack(nif, c);
    return;
  }

  if ((s->flags & ACK) == 0U) {
    return;
  }

  // Data before rcv_nxt is a retransmission: only what is new is taken
  if (SEQ_LT(s->seq, c->rcv_nxt)) {
    uint32_t dup = c->rcv_nxt - s->seq;

    if (dup >= s->len) {
      dup = (uint32_t)s->len;
    }
    s->data += dup;
    s->len -= dup;
    s->seq += dup;
  }

  // ACKs of what was never sent, or older than a window, are answered and dropped
  if (SEQ_GT(s->ack, c->snd_max)) {
    prv_challenge_ack(nif, c);
    return;
  }
  if (SEQ_LT(s->ack, c->snd_una - c->max_snd_wnd)) {
    prv_challenge_ack(nif, c);
    return;
  }

  if (c->state == PBL_NET__TCP_SYN_RCVD) {
    if (!SEQ_GT(s->ack, c->snd_una)) {
      prv_reset_for(nif, s);
      return;
    }
    c->state = PBL_NET__TCP_ESTABLISHED;
    c->snd_una = s->ack;
    c->snd_wnd = (uint32_t)s->wnd << c->snd_wscale;
    c->max_snd_wnd = c->snd_wnd;
    c->snd_wl1 = s->seq;
    c->snd_wl2 = s->ack;
    c->rto_at = 0U;
    c->retries = 0U;
    prv_event(c);
  }

  if (SEQ_GT(s->ack, c->snd_una)) {
    prv_new_ack(nif, c, s->ack);
  } else if (s->ack == c->snd_una && s->len == 0U && !fin &&
             ((uint32_t)s->wnd << c->snd_wscale) == c->snd_wnd) {
    prv_dup_ack(nif, c);
  }

  if (SEQ_LT(c->snd_wl1, s->seq) || (c->snd_wl1 == s->seq && SEQ_LEQ(c->snd_wl2, s->ack))) {
    c->snd_wnd = (uint32_t)s->wnd << c->snd_wscale;
    c->max_snd_wnd = PBL_MAX(c->max_snd_wnd, c->snd_wnd);
    c->snd_wl1 = s->seq;
    c->snd_wl2 = s->ack;
    if (c->snd_wnd != 0U) {
      c->persist_at = 0U;
      c->persist_until = 0U;
    }
  }

  // Our FIN acknowledged
  if (c->fin_sent && s->ack == c->snd_max) {
    if (c->state == PBL_NET__TCP_FIN_WAIT_1) {
      c->state = PBL_NET__TCP_FIN_WAIT_2;
      if (c->fd < 0) {
        prv_arm(&c->timewait_at, FIN_WAIT_MS);
      }
    } else if (c->state == PBL_NET__TCP_CLOSING) {
      prv_time_wait(c);
    } else if (c->state == PBL_NET__TCP_LAST_ACK) {
      prv_finish(c, 0);
      return;
    }
  }

  if (c->state == PBL_NET__TCP_TIME_WAIT) {
    if (fin) {
      prv_send(nif, c, c->snd_nxt, ACK, 0U, 0U);
      prv_arm(&c->timewait_at, TIMEWAIT_MS);
    }
    return;
  }

  if (s->len != 0U || fin) {
    bool took_fin = false;

    if (c->state == PBL_NET__TCP_ESTABLISHED || c->state == PBL_NET__TCP_FIN_WAIT_1 ||
        c->state == PBL_NET__TCP_FIN_WAIT_2) {
      size_t before = c->rx_len;

      took_fin = prv_rx_data(c, s->seq, s->data, s->len, fin);
      if (c->rx_len != before || took_fin) {
        prv_event(c);
      }
      if (++c->unacked_segs >= 2U || took_fin) {
        c->ack_now = true;
      } else if (c->delack_at == 0U) {
        prv_arm(&c->delack_at, DELACK_MS);
      }
    } else {
      c->ack_now = true;
    }

    if (took_fin) {
      if (c->state == PBL_NET__TCP_ESTABLISHED) {
        c->state = PBL_NET__TCP_CLOSE_WAIT;
      } else if (c->state == PBL_NET__TCP_FIN_WAIT_1) {
        c->state = PBL_NET__TCP_CLOSING;
      } else {
        // The last ACK, owed before waiting
        prv_send(nif, c, c->snd_nxt, ACK, 0U, 0U);
        prv_time_wait(c);
      }
    }
  }

  prv_output(nif, c);
}

static void prv_input(struct pbl_net__if *nif, struct pbl_net__buf *b, struct seg *s) {
  struct pbl_net__rd rd = pbl_net__rd(pbl_net__buf_data(b), b->len);
  struct pbl_net__tcp_conn *c, *l;
  size_t off;
  uint16_t sum;

  s->src.port = pbl_net__rd_be16(&rd);
  s->dst.port = pbl_net__rd_be16(&rd);
  s->seq = pbl_net__rd_be32(&rd);
  s->ack = pbl_net__rd_be32(&rd);
  off = (size_t)(pbl_net__rd_u8(&rd) >> 4) * 4U;
  s->flags = pbl_net__rd_u8(&rd) & 0x3FU;
  s->wnd = pbl_net__rd_be16(&rd);
  s->wscale = -1;

  sum = s->src.family == PBL_NET_IPV4
            ? pbl_net__ipv4_cksum(&s->src.ipv4, &s->dst.ipv4, PBL_NET__IP_PROTO_TCP,
                                  pbl_net__buf_data(b), b->len)
            : pbl_net__ipv6_cksum(&s->src.ipv6, &s->dst.ipv6, PBL_NET__IP_PROTO_TCP,
                                  pbl_net__buf_data(b), b->len);

  if (!pbl_net__rd_ok(&rd) || off < HDR_LEN || off > b->len || sum != 0U || s->src.port == 0U ||
      s->dst.port == 0U || ((s->flags & SYN) != 0U && (s->flags & (FIN | RST)) != 0U) ||
      !prv_parse_options(&pbl_net__buf_data(b)[HDR_LEN], off - HDR_LEN, s)) {
    nif->stats.rx_dropped++;
    goto out;
  }

  s->data = &pbl_net__buf_data(b)[off];
  s->len = b->len - off;

  c = prv_lookup(nif, s, &l);

  if (c == nullptr && l != nullptr) {
    if ((s->flags & RST) != 0U) {
      goto out;
    }
    // A listener with as many connections waiting to be accepted as its backlog takes no more,
    // and answers nothing, so that peers try again rather than give up
    if ((s->flags & SYN) != 0U && (s->flags & ACK) == 0U) {
      if (prv_children(prv_index(l), true) >= l->backlog) {
        nif->stats.rx_dropped++;
      } else if (prv_children(prv_index(l), false) >= l->backlog || !prv_new_child(nif, l, s)) {
        prv_cookie_syn_ack(nif, s);
      }
      goto out;
    }
    if ((s->flags & (SYN | ACK)) == ACK) {
      bool full = false;

      c = prv_cookie_ack(nif, l, s, &full);
      if (full) {
        nif->stats.rx_dropped++;
        goto out;
      }
    }
  }

  if (c == nullptr) {
    prv_reset_for(nif, s);
  } else if (c->state == PBL_NET__TCP_SYN_SENT) {
    prv_syn_sent(nif, c, s);
  } else {
    prv_process(nif, c, s);
  }

out:
  pbl_net__buf_free(b);
}

void pbl_net__tcp4_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv4_info *ip) {
  struct seg s = {
    .src = {.family = PBL_NET_IPV4, .scope = nif->index, .ipv4 = ip->src},
    .dst = {.family = PBL_NET_IPV4, .ipv4 = ip->dst},
  };

  // Never to broadcasts or groups
  if (!ip->to_us) {
    nif->stats.rx_dropped++;
    pbl_net__buf_free(b);
    return;
  }

  prv_input(nif, b, &s);
}

void pbl_net__tcp6_input(struct pbl_net__if *nif, struct pbl_net__buf *b,
                         const struct pbl_net__ipv6_info *ip) {
  struct seg s = {
    .src = {.family = PBL_NET_IPV6, .scope = nif->index, .ipv6 = ip->src},
    .dst = {.family = PBL_NET_IPV6, .ipv6 = ip->dst},
  };

  // Never to groups
  if (ip->mcast) {
    nif->stats.rx_dropped++;
    pbl_net__buf_free(b);
    return;
  }

  prv_input(nif, b, &s);
}

/* Timers */

static void prv_rto_expired(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c) {
  uint32_t flight = c->snd_max - c->snd_una;

  c->rto_at = 0U;
  c->rto_ms = PBL_MIN(c->rto_ms * 2U, RTO_MAX_MS);
  c->rtt_timing = false;

  if (c->state == PBL_NET__TCP_SYN_SENT || c->state == PBL_NET__TCP_SYN_RCVD) {
    if (c->retries++ >= SYN_RETRIES) {
      if (c->state == PBL_NET__TCP_SYN_RCVD && c->listener >= 0) {
        prv_free(c);
      } else {
        prv_finish(c, -ETIMEDOUT);
      }
      return;
    }
    prv_send_syn(nif, c);
    return;
  }

  if (c->retries++ >= DATA_RETRIES) {
    prv_abort(nif, c, -ETIMEDOUT);
    return;
  }

  // All in flight goes again, from a congestion window of one segment (RFC 5681)
  c->ssthresh = PBL_MAX(flight / 2U, 2U * c->mss);
  c->cwnd = c->mss;
  c->in_recovery = false;
  c->dupacks = 0U;
  c->snd_nxt = c->snd_una;
  prv_output(nif, c);
  if (c->rto_at == 0U && c->snd_una != c->snd_max) {
    prv_arm(&c->rto_at, c->rto_ms);
  }
}

// Data held too long: a window too small to fill takes what fits (RFC 1122), and a peer that keeps
// its window shut is asked for it below the window, so that it answers, until it has kept it shut
// too long
static void prv_persist_expired(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c) {
  c->persist_at = 0U;

  if (c->snd_wnd != 0U) {
    prv_push(nif, c, true);
    return;
  }

  if (prv_now() >= c->persist_until) {
    prv_abort(nif, c, -ETIMEDOUT);
    return;
  }

  prv_send(nif, c, c->snd_una - 1U, ACK, 0U, 0U);
  c->rto_ms = PBL_MIN(c->rto_ms * 2U, RTO_MAX_MS);
  prv_arm(&c->persist_at, c->rto_ms);
}

// Nothing received for long: with nothing to send, which would tell if the peer is gone, it is
// asked for an ACK below the window, until it has failed to answer too often
static void prv_ka_expired(struct pbl_net__if *nif, struct pbl_net__tcp_conn *c) {
  c->ka_at = 0U;

  if (!prv_synchronized(c) || c->state == PBL_NET__TCP_TIME_WAIT || c->tx_len != 0U ||
      c->snd_una != c->snd_max) {
    prv_ka_arm(c);
    return;
  }

  if (c->ka_probes >= c->ka_count) {
    prv_abort(nif, c, -ETIMEDOUT);
    return;
  }

  c->ka_probes++;
  prv_send(nif, c, c->snd_una - 1U, ACK, 0U, 0U);
  c->ka_at = prv_now() + c->ka_interval_s * 1000U;
}

bool pbl_net__tcp_tick(void) {
  uint64_t now = prv_now();
  bool armed = false;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    struct pbl_net__if *nif = prv_if(c);

    if (c->state <= PBL_NET__TCP_LISTEN || nif == nullptr) {
      continue;
    }

    if (c->timewait_at != 0U && now >= c->timewait_at) {
      c->timewait_at = 0U;
      if (c->state == PBL_NET__TCP_TIME_WAIT) {
        prv_finish(c, 0);
      } else {
        // An orphan the peer never finished
        prv_abort(nif, c, -ETIMEDOUT);
      }
      continue;
    }

    if (c->rto_at != 0U && now >= c->rto_at) {
      prv_rto_expired(nif, c);
    }

    if (c->persist_at != 0U && now >= c->persist_at && prv_synchronized(c)) {
      prv_persist_expired(nif, c);
    }

    if (c->delack_at != 0U && now >= c->delack_at) {
      c->delack_at = 0U;
      c->ack_now = true;
      prv_output(nif, c);
    }

    armed = armed || (c->state > PBL_NET__TCP_LISTEN &&
                      (c->rto_at | c->persist_at | c->delack_at | c->timewait_at) != 0U);
  }

  return armed;
}

void pbl_net__tcp_keepalive_tick(void) {
  uint64_t now = prv_now();

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];
    struct pbl_net__if *nif = prv_if(c);

    if (c->state > PBL_NET__TCP_LISTEN && nif != nullptr && c->ka_at != 0U && now >= c->ka_at) {
      prv_ka_expired(nif, c);
    }
  }
}

void pbl_net__tcp_addr_gone(const struct pbl_net_sockaddr *addr) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    // Nothing is sent: it would not go from the address
    if (c->state > PBL_NET__TCP_LISTEN && c->family == addr->family &&
        prv_addr_eq(&c->local, addr)) {
      prv_finish(c, -ECONNABORTED);
    }
  }
}

void pbl_net__tcp_reset(void) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    prv_free(&pbl_net__tcp_conns[i]);
  }
  pbl_net__rate_init(&s_rst_rate, RST_BURST);
  pbl_net__rate_init(&s_challenge_rate, CHALLENGE_BURST);
}

/* The API of connections */

static struct pbl_net__tcp_conn *prv_conn(int conn) {
  return &pbl_net__tcp_conns[conn];
}

// Whether a closed connection was once open or opening, rather than not connected yet
static bool prv_over(const struct pbl_net__tcp_conn *c) {
  return c->state == PBL_NET__TCP_CLOSED && c->remote.port != 0U;
}

int pbl_net__tcp_open(uint8_t family, int fd) {
  struct pbl_net__tcp_conn *c = prv_alloc();

  if (c == nullptr) {
    return -EMFILE;
  }

  c->state = PBL_NET__TCP_CLOSED;
  c->family = family;
  c->fd = (int8_t)fd;
  c->local.family = family;
  c->remote.family = family;

  return prv_index(c);
}

// Taken by a listener or a socket bound and not connected; connections apart are told by their
// peers
static bool prv_port_bound(uint8_t family, uint16_t port) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    const struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    if (c->family == family && c->local.port == port &&
        (c->state == PBL_NET__TCP_LISTEN ||
         (c->state == PBL_NET__TCP_CLOSED && c->fd >= 0 && !prv_over(c)))) {
      return true;
    }
  }

  return false;
}

// Another connection between the same addresses and ports
static bool prv_pair_used(const struct pbl_net__tcp_conn *self,
                          const struct pbl_net_sockaddr *local,
                          const struct pbl_net_sockaddr *remote) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    const struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    if (c != self && c->state > PBL_NET__TCP_LISTEN && c->family == local->family &&
        c->local.port == local->port && c->remote.port == remote->port &&
        prv_addr_eq(&c->local, local) && prv_addr_eq(&c->remote, remote)) {
      return true;
    }
  }

  return false;
}

static bool prv_port_used(uint8_t family, uint16_t port) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    const struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    if (c->state != PBL_NET__TCP_FREE && c->family == family && c->local.port == port) {
      return true;
    }
  }

  return false;
}

int pbl_net__tcp_bind(int conn, const struct pbl_net_sockaddr *addr) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);
  uint16_t port = addr->port;

  if (addr->family != c->family) {
    return -EAFNOSUPPORT;
  }

  if (c->state != PBL_NET__TCP_CLOSED || c->local.port != 0U) {
    return -EINVAL;
  }

  if (!prv_addr_any(addr) && pbl_net__owner(addr) == nullptr) {
    return -EADDRNOTAVAIL;
  }

  if (port == 0U) {
    uint32_t r;
    int ret = pbl_net__random_u32(&r);

    if (ret != 0) {
      return ret;
    }

    for (uint32_t i = 0U; i < PORT_DYNAMIC_COUNT && port == 0U; i++) {
      uint16_t p = (uint16_t)(PORT_DYNAMIC_FIRST + (r + i) % PORT_DYNAMIC_COUNT);

      if (!prv_port_used(c->family, p)) {
        port = p;
      }
    }
    if (port == 0U) {
      return -EAGAIN;
    }
  } else if (prv_port_bound(c->family, port)) {
    return -EADDRINUSE;
  }

  c->local = *addr;
  c->local.port = port;

  return 0;
}

int pbl_net__tcp_listen(int conn, int backlog) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);
  int ret;

  if (c->state == PBL_NET__TCP_LISTEN) {
    return 0;
  }

  if (c->state != PBL_NET__TCP_CLOSED || prv_over(c)) {
    return -EINVAL;
  }

  if (c->local.port == 0U) {
    ret = pbl_net__tcp_bind(conn, &(struct pbl_net_sockaddr){.family = c->family});
    if (ret != 0) {
      return ret;
    }
  }

  c->backlog = (uint8_t)PBL_MAX(1, PBL_MIN(backlog, CONFIG_NET_TCP_CONNS - 1));
  c->state = PBL_NET__TCP_LISTEN;

  return 0;
}

int pbl_net__tcp_accept(int conn, int fd, struct pbl_net_sockaddr *from) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];

    if (c->listener == conn && prv_synchronized(c) && c->state != PBL_NET__TCP_FREE) {
      c->listener = -1;
      c->fd = (int8_t)fd;
      if (from != nullptr) {
        *from = c->remote;
      }
      return (int)i;
    }
  }

  return -EAGAIN;
}

int pbl_net__tcp_connect(int conn, const struct pbl_net_sockaddr *addr) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);
  struct pbl_net__if *nif;
  struct pbl_net_sockaddr local;
  int ret;

  if (c->state == PBL_NET__TCP_SYN_SENT || c->state == PBL_NET__TCP_SYN_RCVD) {
    return -EALREADY;
  }
  if (c->state != PBL_NET__TCP_CLOSED || prv_over(c)) {
    return -EISCONN;
  }
  if (addr->family != c->family) {
    return -EAFNOSUPPORT;
  }
  if (addr->port == 0U || prv_addr_any(addr)) {
    return -EINVAL;
  }
  nif = c->if_bound ? pbl_net__if_get(c->ifindex) : pbl_net__route(addr);
  if (nif == nullptr) {
    return -EADDRNOTAVAIL;
  }
  if (pbl_net__is_loopback(addr) && !nif->loopback) {
    return -EINVAL;
  }
  if (addr->family == PBL_NET_IPV4
          ? addr->ipv4.b[0] >= 224U || pbl_net__ipv4_is_broadcast(nif, &addr->ipv4)
          : pbl_net__ipv6_is_mcast(&addr->ipv6)) {
    return -EINVAL;
  }
  if (!nif->link_up) {
    return -ENETDOWN;
  }

  local = c->local;
  if (!prv_addr_any(&local)) {
    if (!pbl_net__if_sends_from(nif, &local)) {
      return -EADDRNOTAVAIL;
    }
  } else if (addr->family == PBL_NET_IPV4) {
    if (!nif->ipv4_set) {
      return -EADDRNOTAVAIL;
    }
    local.ipv4 = *pbl_net__ipv4_src(nif, &addr->ipv4);
  } else {
    ret = pbl_net__ipv6_select_src(nif, &addr->ipv6, &local.ipv6);
    if (ret != 0) {
      return ret;
    }
  }

  if (c->local.port == 0U) {
    ret = pbl_net__tcp_bind(conn, &(struct pbl_net_sockaddr){.family = c->family});
    if (ret != 0) {
      return ret;
    }
    local.port = c->local.port;
  } else if (prv_pair_used(c, &local, addr)) {
    return -EADDRNOTAVAIL;
  }

  c->local = local;
  c->remote = *addr;
  prv_init_conn(c, nif);
  c->wscale_ok = true;
  c->iss = prv_isn(&c->local, &c->remote);
  c->snd_una = c->iss;
  c->snd_nxt = c->iss + 1U;
  c->snd_max = c->snd_nxt;
  c->state = PBL_NET__TCP_SYN_SENT;
  prv_send_syn(nif, c);

  return 0;
}

int pbl_net__tcp_status(int conn) {
  const struct pbl_net__tcp_conn *c = prv_conn(conn);

  if (c->state == PBL_NET__TCP_SYN_SENT || c->state == PBL_NET__TCP_SYN_RCVD) {
    return -EINPROGRESS;
  }
  if (c->state == PBL_NET__TCP_CLOSED) {
    return c->err != 0 ? c->err : -ENOTCONN;
  }
  if (c->state == PBL_NET__TCP_LISTEN) {
    return -ENOTCONN;
  }

  return 0;
}

int pbl_net__tcp_send(int conn, const void *data, size_t len) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);
  struct pbl_net__if *nif = prv_if(c);
  size_t room = sizeof(c->tx) - c->tx_len;
  size_t at, first;

  if (c->err != 0) {
    return c->err;
  }
  if (c->fin_queued) {
    return -EPIPE;
  }
  if (c->state != PBL_NET__TCP_ESTABLISHED && c->state != PBL_NET__TCP_CLOSE_WAIT &&
      c->state != PBL_NET__TCP_SYN_SENT && c->state != PBL_NET__TCP_SYN_RCVD) {
    return -ENOTCONN;
  }
  if (room == 0U) {
    return -EAGAIN;
  }

  len = PBL_MIN(len, room);
  at = (c->tx_head + c->tx_len) % sizeof(c->tx);
  first = PBL_MIN(len, sizeof(c->tx) - at);
  memcpy(&c->tx[at], data, first);
  memcpy(c->tx, (const uint8_t *)data + first, len - first);
  c->tx_len += len;

  prv_output(nif, c);

  return (int)len;
}

int pbl_net__tcp_recv(int conn, void *buf, size_t len) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);
  struct pbl_net__if *nif = prv_if(c);
  uint32_t before = SEQ_GT(c->rcv_adv, c->rcv_nxt) ? c->rcv_adv - c->rcv_nxt : 0U;
  size_t first;

  if (c->rx_len == 0U) {
    if (c->fin_received) {
      return 0;
    }
    if (c->err != 0) {
      return c->err;
    }
    return prv_synchronized(c) || c->state == PBL_NET__TCP_SYN_SENT ||
                   c->state == PBL_NET__TCP_SYN_RCVD
               ? -EAGAIN
               : -ENOTCONN;
  }

  len = PBL_MIN(len, c->rx_len);
  first = PBL_MIN(len, sizeof(c->rx) - c->rx_head);
  memcpy(buf, &c->rx[c->rx_head], first);
  memcpy((uint8_t *)buf + first, c->rx, len - first);
  c->rx_head = (c->rx_head + len) % sizeof(c->rx);
  c->rx_len -= len;

  // The window opened enough to be worth telling (RFC 1122)
  if (prv_synchronized(c) && !c->fin_received) {
    uint32_t free = (uint32_t)(sizeof(c->rx) - c->rx_len);
    uint32_t grown = free - before;

    // Only once prv_rcv_wnd() moves it: an ACK of the same window would count as a duplicate
    if (grown >= 2U * c->mss || (before < c->mss && free >= sizeof(c->rx) / 2U &&
                                 (grown >= c->mss || grown >= sizeof(c->rx) / 2U))) {
      c->ack_now = true;
      prv_output(nif, c);
    }
  }

  return (int)len;
}

int pbl_net__tcp_shutdown(int conn) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);
  struct pbl_net__if *nif = prv_if(c);

  if (c->state < PBL_NET__TCP_SYN_SENT) {
    return c->err != 0 ? c->err : -ENOTCONN;
  }

  if (!c->fin_queued) {
    c->fin_queued = true;
    prv_output(nif, c);
  }

  return 0;
}

void pbl_net__tcp_close(int conn) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);
  struct pbl_net__if *nif = prv_if(c);

  c->fd = -1;

  switch (c->state) {
    case PBL_NET__TCP_LISTEN:
      // Its connections not accepted go with it
      for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
        struct pbl_net__tcp_conn *child = &pbl_net__tcp_conns[i];

        if (child->state != PBL_NET__TCP_FREE && child->listener == conn) {
          child->listener = -1;
          prv_abort(prv_if(child), child, -ECONNRESET);
        }
      }
      prv_free(c);
      return;
    case PBL_NET__TCP_CLOSED:
    case PBL_NET__TCP_SYN_SENT:
      prv_free(c);
      return;
    case PBL_NET__TCP_TIME_WAIT:
      return;
    default:
      break;
  }

  // Data left unread is lost: the peer is told so with a reset (RFC 9293 3.6)
  if (c->rx_len != 0U) {
    prv_abort(nif, c, -ECONNRESET);
    return;
  }

  if (!c->fin_queued) {
    c->fin_queued = true;
    prv_output(nif, c);
  }

  if (c->state == PBL_NET__TCP_FIN_WAIT_2) {
    prv_arm(&c->timewait_at, FIN_WAIT_MS);
  }
}

int pbl_net__tcp_bind_to_if(int conn, uint8_t ifindex) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);

  if (c->state != PBL_NET__TCP_CLOSED || prv_over(c)) {
    return -EISCONN;
  }

  c->ifindex = ifindex;
  c->if_bound = ifindex != 0U;

  return 0;
}

void pbl_net__tcp_set_keepalive(int conn, const struct pbl_net_keepalive *ka) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);

  c->ka_idle_s = ka != nullptr ? ka->idle_s : 0U;
  c->ka_interval_s = ka != nullptr ? ka->interval_s : 0U;
  c->ka_count = ka != nullptr ? ka->count : 0U;
  c->ka_at = 0U;
  if (c->state > PBL_NET__TCP_LISTEN) {
    prv_ka_arm(c);
  }
}

void pbl_net__tcp_set_nodelay(int conn, bool on) {
  struct pbl_net__tcp_conn *c = prv_conn(conn);
  struct pbl_net__if *nif = prv_if(c);

  c->nodelay = on;
  // What was held goes now
  if (on && nif != nullptr) {
    prv_output(nif, c);
  }
}

void pbl_net__tcp_pmtu(struct pbl_net__if *nif, const struct pbl_net_sockaddr *local,
                       const struct pbl_net_sockaddr *remote, uint32_t seq, uint32_t mtu) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
    struct pbl_net__tcp_conn *c = &pbl_net__tcp_conns[i];
    uint16_t mss;

    if (c->state <= PBL_NET__TCP_LISTEN || c->ifindex != nif->index ||
        c->local.port != local->port || c->remote.port != remote->port ||
        !prv_addr_eq(&c->local, local) || !prv_addr_eq(&c->remote, remote)) {
      continue;
    }

    // Only for what is in flight, which someone off the path does not know (RFC 5927)
    if (SEQ_LT(seq, c->snd_una) || SEQ_GEQ(seq, c->snd_max)) {
      return;
    }

    // What was lost goes again in smaller segments, the congestion window as it was. Also when
    // another connection had lowered the path already.
    (void)pbl_net__pmtu_update(nif, remote, mtu);
    mss = prv_path_mss(nif, remote);
    if (mss < c->mss) {
      c->mss = mss;
      if (prv_synchronized(c)) {
        c->snd_nxt = c->snd_una;
        prv_output(nif, c);
      }
    }
    return;
  }
}

uint8_t pbl_net__tcp_poll(int conn) {
  const struct pbl_net__tcp_conn *c = prv_conn(conn);
  uint8_t ev = 0U;

  if (c->state == PBL_NET__TCP_LISTEN) {
    for (size_t i = 0U; i < PBL_ARRAY_SIZE(pbl_net__tcp_conns); i++) {
      const struct pbl_net__tcp_conn *child = &pbl_net__tcp_conns[i];

      if (child->state != PBL_NET__TCP_FREE && child->listener == conn && prv_synchronized(child)) {
        return PBL_NET_POLLIN;
      }
    }
    return 0U;
  }

  if (c->rx_len != 0U || c->fin_received || c->err != 0) {
    ev |= PBL_NET_POLLIN;
  }
  if (c->err != 0) {
    ev |= PBL_NET_POLLERR | PBL_NET_POLLHUP;
  } else if (c->state == PBL_NET__TCP_CLOSED) {
    ev |= PBL_NET_POLLHUP;
  } else if ((c->state == PBL_NET__TCP_ESTABLISHED || c->state == PBL_NET__TCP_CLOSE_WAIT) &&
             !c->fin_queued && c->tx_len < sizeof(c->tx)) {
    ev |= PBL_NET_POLLOUT;
  }

  return ev;
}

int pbl_net__tcp_peer(int conn, struct pbl_net_sockaddr *addr) {
  const struct pbl_net__tcp_conn *c = prv_conn(conn);

  if (c->state <= PBL_NET__TCP_LISTEN) {
    return -ENOTCONN;
  }

  *addr = c->remote;

  return 0;
}

void pbl_net__tcp_local(int conn, struct pbl_net_sockaddr *addr) {
  *addr = prv_conn(conn)->local;
}
