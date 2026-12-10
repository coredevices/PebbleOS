/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/uart.h>
#include <pbl/logging/logging.h>
#include <pbl/net/ppp.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#ifdef CONFIG_NET_PPP_CHAP
#include <mbedtls/md5.h>
#endif

PBL_LOG_MODULE_DECLARE(net, CONFIG_NET_LOG_LEVEL);

// PPP (RFC 1661) over a serial port, in HDLC-like framing (RFC 1662), as the side that asks for
// its addresses: LCP, PAP (RFC 1334) or CHAP with MD5 (RFC 1994) if the peer asks for either, IPCP
// (RFC 1332) with DNS servers (RFC 1877), and IPV6CP (RFC 5072). Nothing is compressed. A link that
// fails, or that the peer ends, is tried again after a while, until stopped. Received bytes go from
// the port's interrupt to a ring that the network thread takes frames from; frames to send wait in
// a short queue and go to the port as it has room.

#define PROTO_IPV4   0x0021U
#define PROTO_IPV6   0x0057U
#define PROTO_IPCP   0x8021U
#define PROTO_IPV6CP 0x8057U
#define PROTO_LCP    0xC021U
#define PROTO_PAP    0xC023U
#define PROTO_CHAP   0xC223U

#define FLAG      0x7EU
#define ESCAPE    0x7DU
#define ESCAPE_X  0x20U
#define ADDRESS   0xFFU
#define CONTROL   0x03U
#define FCS_INIT  0xFFFFU
#define FCS_GOOD  0xF0B8U
#define FCS_LEN   2U
#define FRAME_HDR 4U

#define CODE_CONF_REQ  1U
#define CODE_CONF_ACK  2U
#define CODE_CONF_NAK  3U
#define CODE_CONF_REJ  4U
#define CODE_TERM_REQ  5U
#define CODE_TERM_ACK  6U
#define CODE_CODE_REJ  7U
#define CODE_PROTO_REJ 8U
#define CODE_ECHO_REQ  9U
#define CODE_ECHO_REP  10U
#define CODE_DISCARD   11U
#define CODE_IDENT     12U

#define PAP_REQ 1U
#define PAP_ACK 2U
#define PAP_NAK 3U

#define CHAP_CHALLENGE 1U
#define CHAP_RESPONSE  2U
#define CHAP_SUCCESS   3U
#define CHAP_FAILURE   4U
#define CHAP_MD5       5U
#define CHAP_MD5_LEN   16U
// How long the peer has to challenge us and to answer
#define CHAP_TIMEOUT_MS 30000U

enum {
  AUTH_NONE,
  AUTH_PAP,
  AUTH_CHAP,
};

#define LCP_MRU   1U
#define LCP_ACCM  2U
#define LCP_AUTH  3U
#define LCP_MAGIC 5U
#define LCP_PFC   7U
#define LCP_ACFC  8U

#define IPCP_ADDR 3U
#define IPCP_DNS1 129U
#define IPCP_DNS2 131U

#define IPV6CP_IID 1U

#define CP_HDR_LEN  4U
#define OPTS_MAX    64U
#define MRU_DEFAULT 1500U
#define MRU_MIN     1280U

#define RESTART_MS    3000U
#define MAX_CONFIGURE 10U
#define HOLDOFF_MS    5000U
#define ECHO_MS       10000U
#define ECHO_FAILURES 3U
#define TX_RETRY_MS   5U
#define STOP_MS       500U
#define TX_CHUNK      64U

enum cp_state {
  CP_CLOSED,
  // The peer ended it: started again when it asks
  CP_STOPPED,
  CP_REQ_SENT,
  CP_ACK_RCVD,
  CP_ACK_SENT,
  CP_OPENED,
};

enum cp_id {
  CP_LCP,
  CP_IPCP,
  CP_IPV6CP,
  CP_NUM,
};

struct cp {
  uint8_t state;
  // Which of the control protocols, an enum cp_id
  uint8_t id;
  // Identifier of our last request
  uint8_t req_id;
  uint8_t retries;
  uint64_t timer_ms;
  // Options of ours the peer rejected, a bit each
  uint8_t rejected;
};

enum phase {
  PHASE_OFF,
  // Until tried again
  PHASE_HOLDOFF,
  PHASE_ESTABLISH,
  PHASE_AUTH,
  PHASE_NETWORK,
};

static struct {
  const struct pbl_net_ppp_config *cfg;
  struct pbl_net__if *nif;
  uint8_t phase;
  uint64_t holdoff_ms;
  struct cp cps[CP_NUM];

  uint32_t magic;
  uint32_t peer_magic;
  // Control characters the peer wants escaped
  uint32_t tx_accm;
  uint32_t rx_accm;
  // How the peer wants us to say who we are, one of AUTH_*
  uint8_t auth;
  uint8_t pap_id;
  uint8_t auth_retries;
  uint64_t auth_ms;
  // Of the packets that are not configuration requests, whose acknowledgments go by theirs
  uint8_t other_id;
  uint8_t echo_pending;
  uint64_t echo_ms;

  struct pbl_net_ipv4_addr addr;
  struct pbl_net_ipv4_addr peer;
  struct pbl_net_ipv4_addr dns[2];
  uint8_t iid[8];
  uint8_t peer_iid[8];

  // Received bytes, written by the port's interrupt and read by the network thread
  uint8_t ring[CONFIG_NET_PPP_RX_RING_SIZE];
  volatile uint16_t ring_head;
  volatile uint16_t ring_tail;
  volatile bool ring_overrun;
  volatile bool ring_paused;

  // The frame being received, unescaped
  struct pbl_net__buf *rx;
  bool rx_escape;
  bool rx_drop;

  // Frames to send, and how far the first one has gone
  struct pbl_net__buf *tx_head;
  struct pbl_net__buf *tx_tail;
  uint8_t tx_queued;
  uint16_t tx_pos;
  bool tx_started;
  // Control frames escape every control character
  bool tx_all;
  uint8_t tx_chunk[TX_CHUNK];
  uint8_t tx_chunk_len;
} s_ppp;

static const uint16_t s_protos[CP_NUM] = {PROTO_LCP, PROTO_IPCP, PROTO_IPV6CP};

static void prv_link_down(void);
static void prv_lower_down(void);
static void prv_cp_open(struct cp *cp);

/* Frames */

static uint16_t prv_fcs(uint16_t fcs, const uint8_t *data, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    fcs ^= data[i];
    for (int bit = 0; bit < 8; bit++) {
      fcs = (fcs & 1U) != 0U ? (uint16_t)((fcs >> 1) ^ 0x8408U) : (uint16_t)(fcs >> 1);
    }
  }

  return fcs;
}

static bool prv_escaped(uint8_t c, bool all) {
  return c == FLAG || c == ESCAPE || (c < 0x20U && (all || (s_ppp.tx_accm & (1UL << c)) != 0U));
}

// Sends as much of the queued frames as the port takes, waiting @p timeout for room: returns
// whether some is left
static bool prv_tx_run(pbl_timeout_t timeout) {
  const struct pbl_uart *uart = s_ppp.cfg->uart;

  for (;;) {
    struct pbl_net__buf *b = s_ppp.tx_head;
    int ret;

    if (s_ppp.tx_chunk_len != 0U) {
      ret = pbl_uart_write(uart, s_ppp.tx_chunk, s_ppp.tx_chunk_len, timeout);
      if (ret < 0) {
        ret = 0;
      }
      memmove(s_ppp.tx_chunk, &s_ppp.tx_chunk[ret], s_ppp.tx_chunk_len - (size_t)ret);
      s_ppp.tx_chunk_len -= (uint8_t)ret;
      if (s_ppp.tx_chunk_len != 0U) {
        return true;
      }
    }

    if (b == nullptr) {
      return false;
    }

    if (!s_ppp.tx_started) {
      s_ppp.tx_started = true;
      s_ppp.tx_pos = 0U;
      s_ppp.tx_all = pbl_get_be16(&pbl_net__buf_data(b)[2]) == PROTO_LCP;
      s_ppp.tx_chunk[s_ppp.tx_chunk_len++] = FLAG;
    }

    while (s_ppp.tx_pos < b->len && s_ppp.tx_chunk_len + 2U <= TX_CHUNK) {
      uint8_t c = pbl_net__buf_data(b)[s_ppp.tx_pos++];

      if (prv_escaped(c, s_ppp.tx_all)) {
        s_ppp.tx_chunk[s_ppp.tx_chunk_len++] = ESCAPE;
        c ^= ESCAPE_X;
      }
      s_ppp.tx_chunk[s_ppp.tx_chunk_len++] = c;
    }

    if (s_ppp.tx_pos == b->len && s_ppp.tx_chunk_len < TX_CHUNK) {
      s_ppp.tx_chunk[s_ppp.tx_chunk_len++] = FLAG;
      s_ppp.tx_head = b->next;
      if (s_ppp.tx_head == nullptr) {
        s_ppp.tx_tail = nullptr;
      }
      s_ppp.tx_queued--;
      s_ppp.tx_started = false;
      pbl_net__buf_free(b);
    }
  }
}

static void prv_tx_flush(void) {
  while (s_ppp.tx_head != nullptr) {
    struct pbl_net__buf *b = s_ppp.tx_head;

    s_ppp.tx_head = b->next;
    pbl_net__buf_free(b);
  }
  s_ppp.tx_tail = nullptr;
  s_ppp.tx_queued = 0U;
  s_ppp.tx_started = false;
  s_ppp.tx_chunk_len = 0U;
}

// Queues @p b, the information of a frame of @p proto: takes it, sent or not
static int prv_frame_send(struct pbl_net__buf *b, uint16_t proto) {
  uint8_t *h = pbl_net__buf_push(b, FRAME_HDR);
  uint8_t *fcs = h != nullptr ? pbl_net__buf_put(b, FCS_LEN) : nullptr;

  // Several may be sent before the queue is next looked at
  if (s_ppp.tx_queued == CONFIG_NET_PPP_TX_QUEUE) {
    (void)prv_tx_run(PBL_NO_WAIT);
  }
  if (fcs == nullptr || s_ppp.tx_queued == CONFIG_NET_PPP_TX_QUEUE) {
    s_ppp.nif->stats.tx_dropped++;
    pbl_net__buf_free(b);
    return fcs == nullptr ? -EMSGSIZE : -ENOBUFS;
  }

  h[0] = ADDRESS;
  h[1] = CONTROL;
  pbl_put_be16(proto, &h[2]);
  pbl_put_le16((uint16_t)~prv_fcs(FCS_INIT, h, b->len - FCS_LEN), fcs);

  b->next = nullptr;
  if (s_ppp.tx_tail != nullptr) {
    s_ppp.tx_tail->next = b;
  } else {
    s_ppp.tx_head = b;
  }
  s_ppp.tx_tail = b;
  s_ppp.tx_queued++;
  pbl_net__ppp_kick();

  return 0;
}

// A packet of a control protocol: code, identifier, length, then @p data
static void prv_cp_send(uint16_t proto, uint8_t code, uint8_t id, const void *data, size_t len) {
  struct pbl_net__buf *b = pbl_net__buf_alloc(PBL_NET__BUF_TX, PBL_NET__HEADROOM);
  uint8_t *p;

  if (b == nullptr) {
    s_ppp.nif->stats.tx_dropped++;
    return;
  }

  p = pbl_net__buf_put(b, CP_HDR_LEN + len);
  if (p == nullptr) {
    pbl_net__buf_free(b);
    return;
  }

  p[0] = code;
  p[1] = id;
  pbl_put_be16((uint16_t)(CP_HDR_LEN + len), &p[2]);
  if (len != 0U) {
    memcpy(&p[CP_HDR_LEN], data, len);
  }

  (void)prv_frame_send(b, proto);
}

static int prv_if_send(struct pbl_net__if *nif, struct pbl_net__buf *b) {
  uint8_t version = b->len != 0U ? pbl_net__buf_data(b)[0] >> 4 : 0U;
  const struct cp *cp = &s_ppp.cps[version == 4U ? CP_IPCP : CP_IPV6CP];

  if ((version != 4U && version != 6U) || cp->state != CP_OPENED) {
    nif->stats.tx_dropped++;
    pbl_net__buf_free(b);
    return -ENETDOWN;
  }

  return prv_frame_send(b, version == 4U ? PROTO_IPV4 : PROTO_IPV6);
}

static void prv_if_set_filter(struct pbl_net__if *nif, const uint8_t (*mcast)[PBL_NET__MAC_LEN],
                              size_t num_mcast) {
}

static const struct pbl_net__if_ops s_ops = {
  .send = prv_if_send,
  .set_filter = prv_if_set_filter,
};

/* Options */

static size_t prv_put_opt(uint8_t *out, size_t n, uint8_t type, const void *data, size_t len) {
  out[n] = type;
  out[n + 1U] = (uint8_t)(2U + len);
  memcpy(&out[n + 2U], data, len);

  return n + 2U + len;
}

// Our request: what we ask for, less what the peer rejected
static size_t prv_our_opts(const struct cp *cp, uint8_t *out) {
  uint8_t v[4];
  size_t n = 0U;

  switch (cp->id) {
    case CP_LCP:
      if ((cp->rejected & 1U) == 0U) {
        pbl_put_be32(s_ppp.rx_accm, v);
        n = prv_put_opt(out, n, LCP_ACCM, v, 4U);
      }
      if ((cp->rejected & 2U) == 0U) {
        pbl_put_be32(s_ppp.magic, v);
        n = prv_put_opt(out, n, LCP_MAGIC, v, 4U);
      }
      break;
    case CP_IPCP:
      n = prv_put_opt(out, n, IPCP_ADDR, s_ppp.addr.b, 4U);
      if ((cp->rejected & 1U) == 0U) {
        n = prv_put_opt(out, n, IPCP_DNS1, s_ppp.dns[0].b, 4U);
      }
      if ((cp->rejected & 2U) == 0U) {
        n = prv_put_opt(out, n, IPCP_DNS2, s_ppp.dns[1].b, 4U);
      }
      break;
    default:
      n = prv_put_opt(out, n, IPV6CP_IID, s_ppp.iid, 8U);
      break;
  }

  return n;
}

static void prv_new_magic(void) {
  uint32_t v = 0U;

  (void)pbl_net__random_u32(&v);
  s_ppp.magic = v != 0U ? v : 1U;
}

static void prv_new_iid(void) {
  uint32_t v[2] = {0U, 0U};

  (void)pbl_net__random_u32(&v[0]);
  (void)pbl_net__random_u32(&v[1]);
  memcpy(s_ppp.iid, v, sizeof(s_ppp.iid));
  // Not a universal one, nor zero
  s_ppp.iid[0] &= (uint8_t)~0x02U;
  s_ppp.iid[7] |= 0x01U;
}

// Takes what the peer answered to an option of our request: its value if it suggests one with
// @p nak, or the option off the request. Returns false if we cannot go on without it.
static bool prv_our_opt_refused(struct cp *cp, bool nak, uint8_t type, const uint8_t *v,
                                size_t len) {
  switch (cp->id) {
    case CP_LCP:
      if (type == LCP_ACCM) {
        if (nak && len == 4U) {
          s_ppp.rx_accm |= pbl_get_be32(v);
        } else {
          cp->rejected |= 1U;
          s_ppp.rx_accm = UINT32_MAX;
        }
      } else if (type == LCP_MAGIC) {
        if (nak) {
          prv_new_magic();
        } else {
          cp->rejected |= 2U;
          s_ppp.magic = 0U;
        }
      }
      return true;
    case CP_IPCP:
      if (type == IPCP_ADDR) {
        if (!nak || len != 4U || pbl_get_be32(v) == 0U) {
          return false;
        }
        memcpy(s_ppp.addr.b, v, 4U);
      } else if (type == IPCP_DNS1 || type == IPCP_DNS2) {
        size_t i = type == IPCP_DNS1 ? 0U : 1U;

        if (nak && len == 4U) {
          memcpy(s_ppp.dns[i].b, v, 4U);
        } else {
          cp->rejected |= (uint8_t)(1U << i);
        }
      }
      return true;
    default:
      if (type == IPV6CP_IID) {
        if (!nak || len != 8U) {
          return false;
        }
        memcpy(s_ppp.iid, v, 8U);
      }
      return true;
  }
}

// Judges an option of the peer's request: CODE_CONF_ACK, or CODE_CONF_NAK with what we would take
// instead in @p v and @p *len_io, or CODE_CONF_REJ
static uint8_t prv_peer_opt(const struct cp *cp, uint8_t type, uint8_t *v, size_t *len_io) {
  size_t len = *len_io;
  static const uint8_t zero[8];

  switch (cp->id) {
    case CP_LCP:
      switch (type) {
        case LCP_MRU:
          if (len != 2U) {
            return CODE_CONF_REJ;
          }
          if (pbl_get_be16(v) < MRU_MIN) {
            pbl_put_be16(MRU_MIN, v);
            return CODE_CONF_NAK;
          }
          return CODE_CONF_ACK;
        case LCP_ACCM:
          return len == 4U ? CODE_CONF_ACK : CODE_CONF_REJ;
        case LCP_AUTH:
          // Only with something to say
          if (len < 2U || s_ppp.cfg->user == nullptr) {
            return CODE_CONF_REJ;
          }
          if (len == 2U && pbl_get_be16(v) == PROTO_PAP) {
            return CODE_CONF_ACK;
          }
#ifdef CONFIG_NET_PPP_CHAP
          if (len == 3U && pbl_get_be16(v) == PROTO_CHAP && v[2] == CHAP_MD5) {
            return CODE_CONF_ACK;
          }
          // Another protocol or algorithm: the password is best not sent as it is
          pbl_put_be16(PROTO_CHAP, v);
          v[2] = CHAP_MD5;
          *len_io = 3U;
#else
          pbl_put_be16(PROTO_PAP, v);
          *len_io = 2U;
#endif
          return CODE_CONF_NAK;
        case LCP_MAGIC:
          if (len != 4U) {
            return CODE_CONF_REJ;
          }
          // Ours: the line is looped back, or it drew the same
          if (pbl_get_be32(v) == s_ppp.magic || pbl_get_be32(v) == 0U) {
            pbl_put_be32(~s_ppp.magic, v);
            return CODE_CONF_NAK;
          }
          return CODE_CONF_ACK;
        case LCP_PFC:
        case LCP_ACFC:
          return len == 0U ? CODE_CONF_ACK : CODE_CONF_REJ;
        default:
          return CODE_CONF_REJ;
      }
    case CP_IPCP:
      return type == IPCP_ADDR && len == 4U && memcmp(v, zero, 4U) != 0 ? CODE_CONF_ACK
                                                                        : CODE_CONF_REJ;
    default:
      if (type != IPV6CP_IID || len != 8U) {
        return CODE_CONF_REJ;
      }
      if (memcmp(v, zero, 8U) == 0 || memcmp(v, s_ppp.iid, 8U) == 0) {
        memcpy(v, s_ppp.iid, 8U);
        v[7] ^= 0x02U;
        return CODE_CONF_NAK;
      }
      return CODE_CONF_ACK;
  }
}

// Takes an option of the peer's request that was acknowledged
static void prv_peer_opt_taken(const struct cp *cp, uint8_t type, const uint8_t *v) {
  switch (cp->id) {
    case CP_LCP:
      if (type == LCP_MRU) {
        s_ppp.nif->mtu = PBL_MIN(pbl_get_be16(v), (uint16_t)PBL_NET__MTU);
      } else if (type == LCP_ACCM) {
        s_ppp.tx_accm = pbl_get_be32(v);
      } else if (type == LCP_AUTH) {
        s_ppp.auth = pbl_get_be16(v) == PROTO_PAP ? AUTH_PAP : AUTH_CHAP;
      } else if (type == LCP_MAGIC) {
        s_ppp.peer_magic = pbl_get_be32(v);
      }
      break;
    case CP_IPCP:
      memcpy(s_ppp.peer.b, v, 4U);
      break;
    default:
      memcpy(s_ppp.peer_iid, v, 8U);
      break;
  }
}

/* Layers */

static void prv_ipcp_up(void) {
  static const struct pbl_net_ipv4_addr mask = {{255, 255, 255, 255}};
  struct pbl_net_sockaddr dns[2];
  size_t n = 0U;

  for (size_t i = 0U; i < 2U; i++) {
    if (pbl_get_be32(s_ppp.dns[i].b) != 0U) {
      dns[n++] = (struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .ipv4 = s_ppp.dns[i]};
    }
  }

  pbl_net__ipv4_set_addr(s_ppp.nif, &s_ppp.addr, &mask,
                         pbl_get_be32(s_ppp.peer.b) != 0U ? &s_ppp.peer : nullptr);
  pbl_net__dns_set_servers(s_ppp.nif, PBL_NET__DNS_DHCP, dns, n, UINT32_MAX);
}

static void prv_ipcp_down(void) {
  if (s_ppp.nif->ipv4_set) {
    pbl_net__ipv4_set_addr(s_ppp.nif, nullptr, nullptr, nullptr);
    pbl_net__dns_set_servers(s_ppp.nif, PBL_NET__DNS_DHCP, nullptr, 0U, 0U);
  }
  memset(&s_ppp.addr, 0, sizeof(s_ppp.addr));
  memset(&s_ppp.peer, 0, sizeof(s_ppp.peer));
  memset(s_ppp.dns, 0, sizeof(s_ppp.dns));
}

static void prv_ipv6cp_down(void) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_ppp.nif->ipv6_addrs); i++) {
    struct pbl_net__ipv6_ifaddr *ifa = &s_ppp.nif->ipv6_addrs[i];

    if (ifa->state != PBL_NET__IPV6_ADDR_FREE) {
      pbl_net__ipv6_del_addr(s_ppp.nif, ifa);
    }
  }
}

// The network protocols start once the link is established and we are let in
static void prv_network(void) {
  s_ppp.phase = PHASE_NETWORK;
  s_ppp.nif->link_up = true;
  s_ppp.echo_ms = pbl_net__now_ms() + ECHO_MS;
  s_ppp.echo_pending = 0U;
  pbl_net__event(s_ppp.nif, PBL_NET_EVENT_LINK);

  prv_new_iid();
  prv_cp_open(&s_ppp.cps[CP_IPCP]);
  prv_cp_open(&s_ppp.cps[CP_IPV6CP]);
}

static void prv_pap_send(void) {
  uint8_t msg[2U + 2U * UINT8_MAX];
  size_t user_len = strlen(s_ppp.cfg->user);
  size_t pass_len = s_ppp.cfg->password != nullptr ? strlen(s_ppp.cfg->password) : 0U;

  msg[0] = (uint8_t)user_len;
  memcpy(&msg[1], s_ppp.cfg->user, user_len);
  msg[1U + user_len] = (uint8_t)pass_len;
  if (pass_len != 0U) {
    memcpy(&msg[2U + user_len], s_ppp.cfg->password, pass_len);
  }

  prv_cp_send(PROTO_PAP, PAP_REQ, ++s_ppp.pap_id, msg, 2U + user_len + pass_len);
  s_ppp.auth_ms = pbl_net__now_ms() + RESTART_MS;
}

static void prv_cp_up(struct cp *cp) {
  switch (cp->id) {
    case CP_LCP:
      if (s_ppp.auth == AUTH_PAP) {
        s_ppp.phase = PHASE_AUTH;
        s_ppp.auth_retries = MAX_CONFIGURE;
        prv_pap_send();
      } else if (s_ppp.auth == AUTH_CHAP) {
        // The peer challenges
        s_ppp.phase = PHASE_AUTH;
        s_ppp.auth_retries = 0U;
        s_ppp.auth_ms = pbl_net__now_ms() + CHAP_TIMEOUT_MS;
      } else {
        prv_network();
      }
      break;
    case CP_IPCP:
      prv_ipcp_up();
      break;
    default:
      pbl_net__ipv6_link_up_iid(s_ppp.nif, s_ppp.iid);
      break;
  }
}

static void prv_cp_down(struct cp *cp) {
  switch (cp->id) {
    case CP_LCP:
      prv_lower_down();
      break;
    case CP_IPCP:
      prv_ipcp_down();
      break;
    default:
      prv_ipv6cp_down();
      break;
  }
}

/* Option negotiation automaton (RFC 1661 4) */

static void prv_cp_set(struct cp *cp, uint8_t state) {
  bool was_open = cp->state == CP_OPENED;

  cp->state = state;
  if (was_open && state != CP_OPENED) {
    prv_cp_down(cp);
  } else if (!was_open && state == CP_OPENED) {
    PBL_LOG_DBG("PPP protocol %04x open", s_protos[cp->id]);
    prv_cp_up(cp);
  }
}

static void prv_cp_request(struct cp *cp) {
  uint8_t opts[OPTS_MAX];
  size_t n = prv_our_opts(cp, opts);

  prv_cp_send(s_protos[cp->id], CODE_CONF_REQ, ++cp->req_id, opts, n);
  cp->timer_ms = pbl_net__now_ms() + RESTART_MS;
}

static void prv_cp_open(struct cp *cp) {
  cp->rejected = 0U;
  cp->retries = MAX_CONFIGURE;
  cp->state = CP_REQ_SENT;
  prv_cp_request(cp);
}

// It cannot be had: the link goes with LCP, the others are left closed
static void prv_cp_fail(struct cp *cp) {
  if (cp->id == CP_LCP) {
    prv_link_down();
  } else {
    prv_cp_set(cp, CP_CLOSED);
  }
}

// Asks again, as long as there are tries left
static void prv_cp_again(struct cp *cp) {
  if (cp->retries == 0U) {
    prv_cp_fail(cp);
    return;
  }
  cp->retries--;
  prv_cp_set(cp, cp->state == CP_ACK_SENT ? CP_ACK_SENT : CP_REQ_SENT);
  prv_cp_request(cp);
}

// The next option of @p opts at @p *off: false at the end, or at one that is not whole
static bool prv_next_opt(const uint8_t *opts, size_t len, size_t *off, uint8_t *type,
                         const uint8_t **v, size_t *v_len) {
  if (*off + 2U > len || opts[*off + 1U] < 2U || *off + opts[*off + 1U] > len) {
    return false;
  }
  *type = opts[*off];
  *v = &opts[*off + 2U];
  *v_len = opts[*off + 1U] - 2U;
  *off += opts[*off + 1U];

  return true;
}

// Answers the peer's request: whether it was acknowledged, or -EINVAL for one not to answer
static int prv_cp_answer(struct cp *cp, uint8_t id, const uint8_t *opts, size_t len) {
  uint8_t reply[OPTS_MAX];
  uint8_t worst = CODE_CONF_ACK;
  uint8_t val[OPTS_MAX];
  const uint8_t *v;
  size_t v_len;
  size_t off = 0U;
  size_t n = 0U;
  uint8_t type;

  if (len > OPTS_MAX) {
    return -EINVAL;
  }

  while (prv_next_opt(opts, len, &off, &type, &v, &v_len)) {
    size_t out_len = v_len;
    uint8_t code;

    memcpy(val, v, v_len);
    code = prv_peer_opt(cp, type, val, &out_len);
    worst = PBL_MAX(worst, code);
  }
  if (off != len) {
    return -EINVAL;
  }

  if (worst == CODE_CONF_ACK) {
    // What it does not ask for is as by default
    if (cp->id == CP_LCP) {
      s_ppp.tx_accm = UINT32_MAX;
      s_ppp.auth = AUTH_NONE;
      s_ppp.nif->mtu = MRU_DEFAULT;
    }
    off = 0U;
    while (prv_next_opt(opts, len, &off, &type, &v, &v_len)) {
      prv_peer_opt_taken(cp, type, v);
    }
    prv_cp_send(s_protos[cp->id], CODE_CONF_ACK, id, opts, len);
    return 1;
  }

  off = 0U;
  while (prv_next_opt(opts, len, &off, &type, &v, &v_len)) {
    size_t out_len = v_len;

    memcpy(val, v, v_len);
    if (prv_peer_opt(cp, type, val, &out_len) != worst) {
      continue;
    }
    // A Nak may be longer than the request: what does not fit waits for the next one
    if (n + 2U + out_len > sizeof(reply)) {
      break;
    }
    n = prv_put_opt(reply, n, type, val, out_len);
  }
  prv_cp_send(s_protos[cp->id], worst, id, reply, n);

  return 0;
}

static void prv_cp_input(struct cp *cp, const uint8_t *p, size_t len) {
  uint16_t proto = s_protos[cp->id];
  const uint8_t *data;
  const uint8_t *v;
  size_t data_len;
  size_t v_len;
  size_t off = 0U;
  uint8_t code, id, type;
  int ret;

  if (len < CP_HDR_LEN || pbl_get_be16(&p[2]) < CP_HDR_LEN || pbl_get_be16(&p[2]) > len) {
    return;
  }
  code = p[0];
  id = p[1];
  data = &p[CP_HDR_LEN];
  data_len = pbl_get_be16(&p[2]) - CP_HDR_LEN;

  if (cp->state == CP_CLOSED) {
    if (code != CODE_TERM_ACK) {
      prv_cp_send(proto, CODE_TERM_ACK, id, nullptr, 0U);
    }
    return;
  }

  switch (code) {
    case CODE_CONF_REQ:
      // One that starts over, of a peer that ended or that negotiates again
      if (cp->state == CP_STOPPED || cp->state == CP_OPENED) {
        prv_cp_set(cp, CP_REQ_SENT);
        cp->retries = MAX_CONFIGURE;
        prv_cp_request(cp);
      }
      ret = prv_cp_answer(cp, id, data, data_len);
      if (ret < 0) {
        return;
      }
      if (ret == 0) {
        prv_cp_set(cp, cp->state == CP_ACK_RCVD ? CP_ACK_RCVD : CP_REQ_SENT);
      } else {
        prv_cp_set(cp, cp->state == CP_ACK_RCVD ? CP_OPENED : CP_ACK_SENT);
      }
      break;
    case CODE_CONF_ACK:
      if (id != cp->req_id) {
        return;
      }
      if (cp->state == CP_REQ_SENT) {
        cp->retries = MAX_CONFIGURE;
        prv_cp_set(cp, CP_ACK_RCVD);
      } else if (cp->state == CP_ACK_SENT) {
        prv_cp_set(cp, CP_OPENED);
      } else if (cp->state != CP_STOPPED) {
        // Crossed: asked again
        prv_cp_set(cp, CP_REQ_SENT);
        prv_cp_request(cp);
      }
      break;
    case CODE_CONF_NAK:
    case CODE_CONF_REJ:
      if (id != cp->req_id || cp->state == CP_STOPPED) {
        return;
      }
      while (prv_next_opt(data, data_len, &off, &type, &v, &v_len)) {
        if (!prv_our_opt_refused(cp, code == CODE_CONF_NAK, type, v, v_len)) {
          prv_cp_fail(cp);
          return;
        }
      }
      prv_cp_again(cp);
      break;
    case CODE_TERM_REQ:
      prv_cp_send(proto, CODE_TERM_ACK, id, nullptr, 0U);
      if (cp->id == CP_LCP) {
        PBL_LOG_DBG("PPP ended by the peer");
        prv_link_down();
      } else {
        prv_cp_set(cp, CP_STOPPED);
      }
      break;
    case CODE_TERM_ACK:
      if (cp->state == CP_OPENED || cp->state == CP_ACK_RCVD) {
        prv_cp_set(cp, CP_REQ_SENT);
        prv_cp_request(cp);
      }
      break;
    case CODE_CODE_REJ:
      break;
    default:
      if (cp->id == CP_LCP && cp->state == CP_OPENED) {
        if (code == CODE_PROTO_REJ && data_len >= 2U) {
          for (size_t i = CP_IPCP; i < CP_NUM; i++) {
            if (pbl_get_be16(data) == s_protos[i]) {
              prv_cp_set(&s_ppp.cps[i], CP_CLOSED);
            }
          }
          break;
        }
        if (code == CODE_ECHO_REQ && data_len >= 4U) {
          uint8_t echo[OPTS_MAX];
          size_t n = PBL_MIN(data_len, sizeof(echo));

          memcpy(echo, data, n);
          pbl_put_be32(s_ppp.magic, echo);
          prv_cp_send(proto, CODE_ECHO_REP, id, echo, n);
          break;
        }
        if (code == CODE_ECHO_REP) {
          s_ppp.echo_pending = 0U;
          break;
        }
      }
      if (cp->id == CP_LCP &&
          (code == CODE_PROTO_REJ || (code >= CODE_ECHO_REQ && code <= CODE_IDENT))) {
        break;
      }
      prv_cp_send(proto, CODE_CODE_REJ, ++s_ppp.other_id, p, PBL_MIN(len, (size_t)OPTS_MAX));
      break;
  }
}

static void prv_cp_timeout(struct cp *cp) {
  if (cp->state == CP_ACK_RCVD) {
    cp->state = CP_REQ_SENT;
  }
  prv_cp_again(cp);
}

/* Link */

static void prv_lcp_start(void) {
  s_ppp.phase = PHASE_ESTABLISH;
  s_ppp.tx_accm = UINT32_MAX;
  s_ppp.rx_accm = 0U;
  s_ppp.auth = AUTH_NONE;
  s_ppp.nif->mtu = MRU_DEFAULT;
  prv_new_magic();
  prv_cp_open(&s_ppp.cps[CP_LCP]);
}

// What runs over the link goes, the link itself is kept
static void prv_lower_down(void) {
  bool was_up = s_ppp.nif->link_up;

  for (size_t i = CP_IPCP; i < CP_NUM; i++) {
    prv_cp_set(&s_ppp.cps[i], CP_CLOSED);
  }
  prv_ipcp_down();
  s_ppp.phase = PHASE_ESTABLISH;
  s_ppp.nif->link_up = false;
  if (was_up) {
    pbl_net__event(s_ppp.nif, PBL_NET_EVENT_LINK);
  }
}

// The link goes, to be tried again after a while
static void prv_link_down(void) {
  s_ppp.cps[CP_LCP].state = CP_CLOSED;
  prv_lower_down();
  s_ppp.phase = PHASE_HOLDOFF;
  s_ppp.holdoff_ms = pbl_net__now_ms() + HOLDOFF_MS;
}

static void prv_auth_refused(void) {
  PBL_LOG_WRN("PPP peer refused the credentials");
  prv_cp_send(PROTO_LCP, CODE_TERM_REQ, ++s_ppp.other_id, nullptr, 0U);
  prv_link_down();
}

static void prv_pap_input(const uint8_t *p, size_t len) {
  if (s_ppp.phase != PHASE_AUTH || s_ppp.auth != AUTH_PAP || len < CP_HDR_LEN ||
      p[1] != s_ppp.pap_id) {
    return;
  }

  if (p[0] == PAP_ACK) {
    prv_network();
  } else if (p[0] == PAP_NAK) {
    prv_auth_refused();
  }
}

#ifdef CONFIG_NET_PPP_CHAP
// Answers a challenge with the hash of its identifier, the password and its value
static void prv_chap_respond(uint8_t id, const uint8_t *value, size_t value_len) {
  const char *password = s_ppp.cfg->password != nullptr ? s_ppp.cfg->password : "";
  size_t user_len = strlen(s_ppp.cfg->user);
  uint8_t msg[1U + CHAP_MD5_LEN + UINT8_MAX];
  mbedtls_md5_context md5;
  int ret;

  mbedtls_md5_init(&md5);
  ret = mbedtls_md5_starts(&md5);
  if (ret == 0) {
    ret = mbedtls_md5_update(&md5, &id, 1U);
  }
  if (ret == 0) {
    ret = mbedtls_md5_update(&md5, (const uint8_t *)password, strlen(password));
  }
  if (ret == 0) {
    ret = mbedtls_md5_update(&md5, value, value_len);
  }
  if (ret == 0) {
    ret = mbedtls_md5_finish(&md5, &msg[1]);
  }
  mbedtls_md5_free(&md5);
  if (ret != 0) {
    return;
  }

  msg[0] = CHAP_MD5_LEN;
  memcpy(&msg[1U + CHAP_MD5_LEN], s_ppp.cfg->user, user_len);
  prv_cp_send(PROTO_CHAP, CHAP_RESPONSE, id, msg, 1U + CHAP_MD5_LEN + user_len);
}

static void prv_chap_input(const uint8_t *p, size_t len) {
  bool lcp_open = s_ppp.cps[CP_LCP].state == CP_OPENED;
  size_t pkt_len;

  if (!lcp_open || s_ppp.auth != AUTH_CHAP || len < CP_HDR_LEN ||
      pbl_get_be16(&p[2]) < CP_HDR_LEN || pbl_get_be16(&p[2]) > len) {
    return;
  }
  pkt_len = pbl_get_be16(&p[2]);

  switch (p[0]) {
    case CHAP_CHALLENGE:
      // At any time, again too
      if (pkt_len < CP_HDR_LEN + 2U || p[CP_HDR_LEN] == 0U ||
          CP_HDR_LEN + 1U + p[CP_HDR_LEN] > pkt_len) {
        return;
      }
      prv_chap_respond(p[1], &p[CP_HDR_LEN + 1U], p[CP_HDR_LEN]);
      break;
    case CHAP_SUCCESS:
      if (s_ppp.phase == PHASE_AUTH) {
        prv_network();
      }
      break;
    case CHAP_FAILURE:
      prv_auth_refused();
      break;
    default:
      break;
  }
}
#endif

// Takes a received frame, checked, from its address field on
static void prv_frame_input(struct pbl_net__buf *b) {
  const uint8_t *p = pbl_net__buf_data(b);
  bool lcp_open = s_ppp.cps[CP_LCP].state == CP_OPENED;
  uint16_t proto;

  // Compressed fields are taken too
  if (b->len >= 2U && p[0] == ADDRESS && p[1] == CONTROL) {
    (void)pbl_net__buf_pull(b, 2U);
    p = pbl_net__buf_data(b);
  }
  if (b->len >= 1U && (p[0] & 1U) != 0U) {
    proto = p[0];
    (void)pbl_net__buf_pull(b, 1U);
  } else if (b->len >= 2U) {
    proto = pbl_get_be16(p);
    (void)pbl_net__buf_pull(b, 2U);
  } else {
    pbl_net__buf_free(b);
    return;
  }
  p = pbl_net__buf_data(b);

  switch (proto) {
    case PROTO_LCP:
      prv_cp_input(&s_ppp.cps[CP_LCP], p, b->len);
      break;
    case PROTO_PAP:
      prv_pap_input(p, b->len);
      break;
#ifdef CONFIG_NET_PPP_CHAP
    case PROTO_CHAP:
      prv_chap_input(p, b->len);
      break;
#endif
    case PROTO_IPCP:
    case PROTO_IPV6CP:
      if (s_ppp.phase == PHASE_NETWORK) {
        prv_cp_input(&s_ppp.cps[proto == PROTO_IPCP ? CP_IPCP : CP_IPV6CP], p, b->len);
      }
      break;
    case PROTO_IPV4:
      if (s_ppp.cps[CP_IPCP].state == CP_OPENED) {
        pbl_net__ipv4_input(s_ppp.nif, b);
        return;
      }
      break;
    case PROTO_IPV6:
      if (s_ppp.cps[CP_IPV6CP].state == CP_OPENED) {
        pbl_net__ipv6_input(s_ppp.nif, b);
        return;
      }
      break;
    default:
      if (lcp_open) {
        uint8_t rej[OPTS_MAX];
        size_t n = PBL_MIN((size_t)b->len, sizeof(rej) - 2U);

        pbl_put_be16(proto, rej);
        memcpy(&rej[2], p, n);
        prv_cp_send(PROTO_LCP, CODE_PROTO_REJ, ++s_ppp.other_id, rej, 2U + n);
      }
      break;
  }

  pbl_net__buf_free(b);
}

static void prv_rx_byte(uint8_t c) {
  uint32_t accm = s_ppp.cps[CP_LCP].state == CP_OPENED ? s_ppp.rx_accm : UINT32_MAX;
  uint8_t *p;

  if (c == FLAG) {
    struct pbl_net__buf *b = s_ppp.rx;
    bool good = b != nullptr && !s_ppp.rx_drop && !s_ppp.rx_escape && b->len > FCS_LEN &&
                prv_fcs(FCS_INIT, pbl_net__buf_data(b), b->len) == FCS_GOOD;

    // Counted already if its rest was let go
    if (b != nullptr && b->len != 0U && !good && !s_ppp.rx_drop) {
      s_ppp.nif->stats.rx_dropped++;
    }
    s_ppp.rx_drop = false;
    s_ppp.rx_escape = false;
    if (good) {
      s_ppp.rx = nullptr;
      (void)pbl_net__buf_trim(b, b->len - FCS_LEN);
      prv_frame_input(b);
    } else if (b != nullptr) {
      (void)pbl_net__buf_trim(b, 0U);
    }
    return;
  }

  if (s_ppp.rx_drop) {
    return;
  }
  if (c == ESCAPE) {
    s_ppp.rx_escape = true;
    return;
  }
  // Put in by the line, not by the peer
  if (c < 0x20U && (accm & (1UL << c)) != 0U) {
    return;
  }
  if (s_ppp.rx_escape) {
    s_ppp.rx_escape = false;
    c ^= ESCAPE_X;
  }

  if (s_ppp.rx == nullptr) {
    s_ppp.rx = pbl_net__buf_alloc(PBL_NET__BUF_RX, 0U);
  }
  p = s_ppp.rx != nullptr ? pbl_net__buf_put(s_ppp.rx, 1U) : nullptr;
  if (p == nullptr) {
    // No buffer, or longer than one: the rest of the frame goes
    s_ppp.rx_drop = true;
    s_ppp.nif->stats.rx_dropped++;
    return;
  }
  *p = c;
}

// From the port's interrupt
static void prv_uart_rx(const struct pbl_uart *uart, uint8_t c, void *arg) {
  uint16_t head = s_ppp.ring_head;
  uint16_t tail = s_ppp.ring_tail;
  uint16_t next = (uint16_t)((head + 1U) % sizeof(s_ppp.ring));
  uint16_t used = (uint16_t)((head + sizeof(s_ppp.ring) - tail) % sizeof(s_ppp.ring));

  if (next == tail) {
    s_ppp.ring_overrun = true;
    return;
  }
  s_ppp.ring[head] = c;
  s_ppp.ring_head = next;

  // Full: a port with flow control holds the peer back until there is room
  if ((uint16_t)((next + 1U) % sizeof(s_ppp.ring)) == tail) {
    s_ppp.ring_paused = true;
    (void)pbl_uart_rx_disable(uart);
    pbl_net__ppp_kick();
    return;
  }

  // At the end of a frame, and before the ring fills within one
  if (c == FLAG || used == sizeof(s_ppp.ring) / 2U) {
    pbl_net__ppp_kick();
  }
}

static uint64_t prv_sooner(uint64_t a, uint64_t b) {
  return a < b ? a : b;
}

uint32_t pbl_net__ppp_poll(void) {
  uint64_t now = pbl_net__now_ms();
  uint64_t next = UINT64_MAX;

  if (s_ppp.phase == PHASE_OFF) {
    return UINT32_MAX;
  }

  if (s_ppp.ring_overrun) {
    s_ppp.ring_overrun = false;
    s_ppp.rx_drop = true;
    s_ppp.nif->stats.rx_dropped++;
  }
  while (s_ppp.ring_tail != s_ppp.ring_head) {
    uint8_t c = s_ppp.ring[s_ppp.ring_tail];

    s_ppp.ring_tail = (uint16_t)((s_ppp.ring_tail + 1U) % sizeof(s_ppp.ring));
    prv_rx_byte(c);
  }
  if (s_ppp.ring_paused) {
    s_ppp.ring_paused = false;
    (void)pbl_uart_rx_enable(s_ppp.cfg->uart, prv_uart_rx, nullptr);
  }

  if (s_ppp.phase == PHASE_HOLDOFF && now >= s_ppp.holdoff_ms) {
    prv_lcp_start();
  }
  for (size_t i = 0U; i < CP_NUM; i++) {
    struct cp *cp = &s_ppp.cps[i];

    if (cp->state >= CP_REQ_SENT && cp->state <= CP_ACK_SENT && now >= cp->timer_ms) {
      prv_cp_timeout(cp);
    }
  }
  if (s_ppp.phase == PHASE_AUTH && now >= s_ppp.auth_ms) {
    if (s_ppp.auth_retries == 0U) {
      prv_link_down();
    } else {
      s_ppp.auth_retries--;
      prv_pap_send();
    }
  }
  if (s_ppp.phase == PHASE_NETWORK && now >= s_ppp.echo_ms) {
    if (s_ppp.echo_pending == ECHO_FAILURES) {
      PBL_LOG_DBG("PPP peer stopped answering");
      prv_link_down();
    } else {
      uint8_t magic[4];

      pbl_put_be32(s_ppp.magic, magic);
      prv_cp_send(PROTO_LCP, CODE_ECHO_REQ, ++s_ppp.other_id, magic, sizeof(magic));
      s_ppp.echo_pending++;
      s_ppp.echo_ms = now + ECHO_MS;
    }
  }

  if (prv_tx_run(PBL_NO_WAIT)) {
    next = now + TX_RETRY_MS;
  }

  if (s_ppp.phase == PHASE_HOLDOFF) {
    next = prv_sooner(next, s_ppp.holdoff_ms);
  }
  for (size_t i = 0U; i < CP_NUM; i++) {
    const struct cp *cp = &s_ppp.cps[i];

    if (cp->state >= CP_REQ_SENT && cp->state <= CP_ACK_SENT) {
      next = prv_sooner(next, cp->timer_ms);
    }
  }
  if (s_ppp.phase == PHASE_AUTH) {
    next = prv_sooner(next, s_ppp.auth_ms);
  }
  if (s_ppp.phase == PHASE_NETWORK) {
    next = prv_sooner(next, s_ppp.echo_ms);
  }

  if (next == UINT64_MAX) {
    return UINT32_MAX;
  }

  return next > now ? (uint32_t)(next - now) : 0U;
}

struct pbl_net__if *pbl_net__ppp_add(void) {
  static const uint8_t mac[PBL_NET__MAC_LEN];

  memset(&s_ppp, 0, sizeof(s_ppp));
  for (uint8_t i = 0U; i < CP_NUM; i++) {
    s_ppp.cps[i].id = i;
  }

  s_ppp.nif = pbl_net__if_add(&s_ops, nullptr, mac, MRU_DEFAULT);
  if (s_ppp.nif != nullptr) {
    memcpy(s_ppp.nif->name, "ppp0", sizeof("ppp0"));
    s_ppp.nif->p2p = true;
  }

  return s_ppp.nif;
}

/* API */

int pbl_net_ppp_start(const struct pbl_net_ppp_config *cfg) {
  int ret;

  if (cfg == nullptr || cfg->uart == nullptr ||
      (cfg->user == nullptr && cfg->password != nullptr) ||
      (cfg->user != nullptr && strlen(cfg->user) > UINT8_MAX) ||
      (cfg->password != nullptr && strlen(cfg->password) > UINT8_MAX)) {
    return -EINVAL;
  }

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }
  if (s_ppp.nif == nullptr) {
    pbl_net__unlock();
    return -ENODEV;
  }
  if (s_ppp.phase != PHASE_OFF) {
    pbl_net__unlock();
    return -EALREADY;
  }

  s_ppp.ring_head = 0U;
  s_ppp.ring_tail = 0U;
  s_ppp.ring_overrun = false;
  s_ppp.ring_paused = false;
  s_ppp.rx_drop = false;
  s_ppp.rx_escape = false;
  s_ppp.cfg = cfg;

  ret = pbl_uart_rx_enable(cfg->uart, prv_uart_rx, nullptr);
  if (ret != 0) {
    s_ppp.cfg = nullptr;
    pbl_net__unlock();
    return ret;
  }

  prv_lcp_start();
  pbl_net__unlock();

  return 0;
}

int pbl_net_ppp_stop(void) {
  const struct pbl_uart *uart;

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }
  if (s_ppp.phase == PHASE_OFF) {
    pbl_net__unlock();
    return -EALREADY;
  }
  uart = s_ppp.cfg->uart;

  // The peer is told, as far as the port takes it in a while
  if (s_ppp.cps[CP_LCP].state != CP_CLOSED) {
    prv_cp_send(PROTO_LCP, CODE_TERM_REQ, ++s_ppp.other_id, nullptr, 0U);
    (void)prv_tx_run(PBL_MSEC(STOP_MS));
  }
  prv_link_down();
  s_ppp.phase = PHASE_OFF;

  (void)pbl_uart_rx_disable(uart);
  prv_tx_flush();
  if (s_ppp.rx != nullptr) {
    pbl_net__buf_free(s_ppp.rx);
    s_ppp.rx = nullptr;
  }
  s_ppp.cfg = nullptr;
  pbl_net__unlock();

  return 0;
}
