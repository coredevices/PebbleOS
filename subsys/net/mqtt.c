/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/net/dns.h>
#include <pbl/net/mqtt.h>
#include <pbl/net/net.h>
#include <pbl/net/socket.h>
#include <pbl/net/tls.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#define PORT     1883U
#define TLS_PORT 8883U
// What is being sent is gathered up to this, so that small packets go out in one piece
#define TX_LEN 256U
// Messages at quality of service 2 taken in, until the broker releases them
#define REL_IDS 8U
// How long acknowledgements and pings may wait for room to be sent
#define CTRL_MS 5000U
// The longest a lookup of the broker's name takes, for each family
#define RESOLVE_MS 5000U
#define STR_MAX    UINT16_MAX
#define REM_MAX    268435455U

enum prv_type {
  TYPE_CONNECT = 1,
  TYPE_CONNACK,
  TYPE_PUBLISH,
  TYPE_PUBACK,
  TYPE_PUBREC,
  TYPE_PUBREL,
  TYPE_PUBCOMP,
  TYPE_SUBSCRIBE,
  TYPE_SUBACK,
  TYPE_UNSUBSCRIBE,
  TYPE_UNSUBACK,
  TYPE_PINGREQ,
  TYPE_PINGRESP,
  TYPE_DISCONNECT,
};

#define CONNECT_USERNAME 0x80U
#define CONNECT_PASSWORD 0x40U
#define CONNECT_RETAIN   0x20U
#define CONNECT_WILL     0x04U
#define CONNECT_CLEAN    0x02U

#define SUBACK_FAILURE 0x80U

struct pbl_net_mqtt {
  const struct pbl_net_mqtt_config *cfg;
  bool used;
  bool tls;
  bool connected;
  bool in_callback;
  bool pinging;
  // A message dropped while waiting for an acknowledgement, for pbl_net_mqtt_process() to report
  bool dropped;
  int s;
  uint16_t next_id;
  // Keep alive interval, in ticks, 0 for none
  uint64_t keep_alive;
  uint64_t last_tx;
  uint64_t ping_at;
  // What is awaited, and whether and how it came
  uint8_t wait_type;
  uint16_t wait_id;
  bool acked;
  uint8_t ack_code;
  // Messages at quality of service 2 given on, not released yet
  uint16_t rel[REL_IDS];
  size_t n_rel;
  // Bytes left of a message too long to take, being dropped
  size_t skip;
  size_t rx_len;
  size_t tx_len;
  uint8_t rx[CONFIG_NET_MQTT_RX_LEN];
  uint8_t tx[TX_LEN];
};

static PBL_MUTEX_DEFINE(s_lock);
static struct pbl_net_mqtt s_clients[CONFIG_NET_MQTT_CLIENTS];

static uint64_t prv_until(pbl_timeout_t timeout) {
  return pbl_timeout_is_forever(timeout) ? UINT64_MAX : pbl_uptime_ticks() + timeout.ticks;
}

static pbl_timeout_t prv_left(uint64_t until) {
  uint64_t now;

  if (until == UINT64_MAX) {
    return PBL_FOREVER;
  }

  now = pbl_uptime_ticks();
  if (now >= until) {
    return PBL_NO_WAIT;
  }

  // Waits beyond what a timeout holds wake up early, and wait again
  return PBL_TICKS(until - now < PBL_TICK_FOREVER ? (pbl_tick_t)(until - now)
                                                  : PBL_TICK_FOREVER - 1U);
}

static uint64_t prv_ctrl_until(void) {
  return pbl_uptime_ticks() + pbl_ms_to_ticks(CTRL_MS);
}

// Connection

static int prv_fail(struct pbl_net_mqtt *c, int err) {
  if (c->s >= 0) {
#ifdef CONFIG_NET_TLS
    if (c->tls) {
      (void)pbl_net_tls_close(c->s);
    } else {
      (void)pbl_net_close(c->s);
    }
#else
    (void)pbl_net_close(c->s);
#endif
    c->s = -1;
  }

  return err;
}

static int prv_send(struct pbl_net_mqtt *c, const void *data, size_t len, uint64_t until) {
  const uint8_t *p = data;

  while (len > 0U) {
    pbl_timeout_t left = prv_left(until);
    int ret;

#ifdef CONFIG_NET_TLS
    ret = c->tls ? pbl_net_tls_send(c->s, p, len, left) : pbl_net_send(c->s, p, len, left);
#else
    ret = pbl_net_send(c->s, p, len, left);
#endif
    // Part of a packet sent leaves the stream unusable
    if (ret < 0) {
      return prv_fail(c, ret == -EAGAIN ? -ETIMEDOUT : ret);
    }
    p += ret;
    len -= (size_t)ret;
  }

  c->last_tx = pbl_uptime_ticks();

  return 0;
}

static int prv_flush(struct pbl_net_mqtt *c, uint64_t until) {
  size_t len = c->tx_len;

  c->tx_len = 0U;

  return prv_send(c, c->tx, len, until);
}

static int prv_put(struct pbl_net_mqtt *c, const void *data, size_t len, uint64_t until) {
  int ret;

  if (c->tx_len + len > sizeof(c->tx)) {
    ret = prv_flush(c, until);
    if (ret != 0) {
      return ret;
    }
  }

  if (len > sizeof(c->tx)) {
    return prv_send(c, data, len, until);
  }

  if (len != 0U) {
    memcpy(&c->tx[c->tx_len], data, len);
  }
  c->tx_len += len;

  return 0;
}

static int prv_put_str(struct pbl_net_mqtt *c, const char *s, size_t len, uint64_t until) {
  uint8_t n[2];
  int ret;

  pbl_put_be16((uint16_t)len, n);
  ret = prv_put(c, n, sizeof(n), until);

  return ret != 0 ? ret : prv_put(c, s, len, until);
}

// Puts the fixed header of a packet: its type and flags, and the length of the rest
static int prv_put_fixed(struct pbl_net_mqtt *c, uint8_t first, size_t rem, uint64_t until) {
  uint8_t b[5];
  size_t n = 0U;

  b[n++] = first;
  do {
    b[n] = (uint8_t)(rem % 128U);
    rem /= 128U;
    if (rem > 0U) {
      b[n] |= 0x80U;
    }
    n++;
  } while (rem > 0U);

  return prv_put(c, b, n, until);
}

// Sends a packet that is only a packet identifier, or nothing with no @p id
static int prv_send_short(struct pbl_net_mqtt *c, uint8_t first, uint16_t id, bool has_id) {
  uint64_t until = prv_ctrl_until();
  uint8_t b[2];
  int ret;

  ret = prv_put_fixed(c, first, has_id ? 2U : 0U, until);
  if (ret == 0 && has_id) {
    pbl_put_be16(id, b);
    ret = prv_put(c, b, sizeof(b), until);
  }

  return ret != 0 ? ret : prv_flush(c, until);
}

static int prv_recv(struct pbl_net_mqtt *c, uint64_t until) {
  pbl_timeout_t left = prv_left(until);
  uint8_t *buf = &c->rx[c->rx_len];
  size_t room = sizeof(c->rx) - c->rx_len;
  int ret;

  // What is dropped goes where the next packet would
  if (c->skip > 0U) {
    room = room < c->skip ? room : c->skip;
  }

#ifdef CONFIG_NET_TLS
  ret = c->tls ? pbl_net_tls_recv(c->s, buf, room, left) : pbl_net_recv(c->s, buf, room, left);
#else
  ret = pbl_net_recv(c->s, buf, room, left);
#endif
  if (ret == -EAGAIN) {
    return ret;
  }
  if (ret <= 0) {
    return prv_fail(c, ret == 0 ? -ECONNRESET : ret);
  }

  if (c->skip > 0U) {
    c->skip -= (size_t)ret;
  } else {
    c->rx_len += (size_t)ret;
  }

  return ret;
}

// Packets taken in

// Reads the fixed header at @p b: 0 with the lengths of the header and the rest, -EAGAIN if it
// has not all come, -EPROTO if it is not MQTT
static int prv_fixed(const uint8_t *b, size_t len, size_t *hdr, size_t *rem) {
  size_t v = 0U;

  for (size_t i = 1U; i < 5U; i++) {
    if (i >= len) {
      return -EAGAIN;
    }
    v |= (size_t)(b[i] & 0x7FU) << (7U * (i - 1U));
    if ((b[i] & 0x80U) == 0U) {
      *hdr = i + 1U;
      *rem = v;
      return 0;
    }
  }

  return -EPROTO;
}

static bool prv_topic_ok(const char *t, size_t len) {
  return len > 0U && memchr(t, '\0', len) == nullptr && memchr(t, '+', len) == nullptr &&
         memchr(t, '#', len) == nullptr;
}

static void prv_ack(struct pbl_net_mqtt *c, uint8_t type, uint16_t id, uint8_t code) {
  if (c->wait_type == type && c->wait_id == id && !c->acked) {
    c->acked = true;
    c->ack_code = code;
  }
}

static bool prv_released(struct pbl_net_mqtt *c, uint16_t id) {
  for (size_t i = 0U; i < c->n_rel; i++) {
    if (c->rel[i] == id) {
      return false;
    }
  }

  return true;
}

static void prv_rel_add(struct pbl_net_mqtt *c, uint16_t id) {
  if (c->n_rel == REL_IDS) {
    memmove(&c->rel[0], &c->rel[1], (REL_IDS - 1U) * sizeof(c->rel[0]));
    c->n_rel--;
  }
  c->rel[c->n_rel++] = id;
}

static void prv_rel_remove(struct pbl_net_mqtt *c, uint16_t id) {
  for (size_t i = 0U; i < c->n_rel; i++) {
    if (c->rel[i] == id) {
      c->rel[i] = c->rel[--c->n_rel];
      return;
    }
  }
}

// Reads the topic and packet identifier of a PUBLISH, @p len bytes of which are at @p p: -EMSGSIZE
// if they are not all there
static int prv_publish_head(uint8_t flags, const uint8_t *p, size_t len, size_t *topic_len,
                            uint16_t *id) {
  uint8_t qos = (flags >> 1) & 0x3U;
  size_t need;

  if (qos > 2U || len < 2U) {
    return -EPROTO;
  }

  *topic_len = pbl_get_be16(p);
  need = 2U + *topic_len + (qos > 0U ? 2U : 0U);
  if (need > len) {
    return -EMSGSIZE;
  }
  if (!prv_topic_ok((const char *)&p[2], *topic_len)) {
    return -EPROTO;
  }

  *id = qos > 0U ? pbl_get_be16(&p[2U + *topic_len]) : 0U;
  if (qos > 0U && *id == 0U) {
    return -EPROTO;
  }

  return 0;
}

// Acknowledges a message taken in
static int prv_publish_ack(struct pbl_net_mqtt *c, uint8_t qos, uint16_t id) {
  if (qos == 1U) {
    return prv_send_short(c, TYPE_PUBACK << 4, id, true);
  }
  if (qos == 2U) {
    return prv_send_short(c, TYPE_PUBREC << 4, id, true);
  }

  return 0;
}

static int prv_publish(struct pbl_net_mqtt *c, uint8_t flags, uint8_t *p, size_t rem) {
  struct pbl_net_mqtt_message msg;
  uint8_t qos = (flags >> 1) & 0x3U;
  size_t topic_len;
  size_t off;
  uint16_t id;
  bool deliver;
  int ret;

  ret = prv_publish_head(flags, p, rem, &topic_len, &id);
  if (ret != 0) {
    return prv_fail(c, -EPROTO);
  }
  off = 2U + topic_len + (qos > 0U ? 2U : 0U);

  // A message at quality of service 2 sent again before it is released was given on already
  deliver = qos < 2U || prv_released(c, id);
  if (qos == 2U && deliver) {
    prv_rel_add(c, id);
  }

  if (deliver && c->cfg->on_message != nullptr) {
    // The topic, moved over its length to end it
    memmove(p, &p[2], topic_len);
    p[topic_len] = '\0';
    msg = (struct pbl_net_mqtt_message){
      .topic = (const char *)p,
      .payload = &p[off],
      .len = rem - off,
      .qos = qos,
      .retain = (flags & 0x1U) != 0U,
    };
    c->in_callback = true;
    c->cfg->on_message(&msg, c->cfg->user);
    c->in_callback = false;
    if (c->s < 0) {
      return -ENOTCONN;
    }
  }

  ret = prv_publish_ack(c, qos, id);

  return ret != 0 ? ret : ((deliver && c->cfg->on_message != nullptr) ? 1 : 0);
}

// Handles a packet: the messages given on, or an error that has ended the connection
static int prv_handle(struct pbl_net_mqtt *c, uint8_t first, uint8_t *p, size_t rem) {
  uint8_t type = first >> 4;
  uint8_t flags = first & 0xFU;
  uint16_t id = rem >= 2U ? pbl_get_be16(p) : 0U;

  // Nothing before the CONNACK, and one only
  if ((type == TYPE_CONNACK) == c->connected) {
    return prv_fail(c, -EPROTO);
  }

  if (type == TYPE_PUBLISH) {
    return prv_publish(c, flags, p, rem);
  }

  if (flags != (type == TYPE_PUBREL ? 0x2U : 0U)) {
    return prv_fail(c, -EPROTO);
  }

  switch (type) {
    case TYPE_CONNACK:
      if (rem != 2U || (p[0] & ~0x1U) != 0U || p[1] > 5U || (p[1] != 0U && p[0] != 0U)) {
        return prv_fail(c, -EPROTO);
      }
      c->connected = true;
      prv_ack(c, TYPE_CONNACK, 0U, (uint8_t)(p[1] | (p[0] << 7)));
      return 0;
    case TYPE_PUBACK:
    case TYPE_PUBCOMP:
    case TYPE_UNSUBACK:
      if (rem != 2U) {
        return prv_fail(c, -EPROTO);
      }
      prv_ack(c, type, id, 0U);
      return 0;
    case TYPE_PUBREC:
      // Released even if no longer awaited, for the broker to be done with it
      return rem != 2U ? prv_fail(c, -EPROTO)
                       : prv_send_short(c, (TYPE_PUBREL << 4) | 0x2U, id, true);
    case TYPE_PUBREL:
      if (rem != 2U) {
        return prv_fail(c, -EPROTO);
      }
      prv_rel_remove(c, id);
      return prv_send_short(c, TYPE_PUBCOMP << 4, id, true);
    case TYPE_SUBACK:
      if (rem != 3U || (p[2] > 2U && p[2] != SUBACK_FAILURE)) {
        return prv_fail(c, -EPROTO);
      }
      prv_ack(c, TYPE_SUBACK, id, p[2]);
      return 0;
    case TYPE_PINGRESP:
      if (rem != 0U) {
        return prv_fail(c, -EPROTO);
      }
      c->pinging = false;
      return 0;
    default:
      return prv_fail(c, -EPROTO);
  }
}

// Acknowledges a message too long to take, and drops it
static int prv_oversize(struct pbl_net_mqtt *c, size_t hdr, size_t rem) {
  uint8_t flags = c->rx[0] & 0xFU;
  size_t topic_len;
  uint16_t id;
  int ret;

  if ((c->rx[0] >> 4) != TYPE_PUBLISH || !c->connected) {
    return prv_fail(c, -EPROTO);
  }

  // Its topic and identifier have to be there to acknowledge it
  ret = prv_publish_head(flags, &c->rx[hdr], c->rx_len - hdr, &topic_len, &id);
  if (ret != 0) {
    return prv_fail(c, ret);
  }

  c->skip = hdr + rem - c->rx_len;
  c->rx_len = 0U;

  ret = prv_publish_ack(c, (flags >> 1) & 0x3U, id);

  return ret != 0 ? ret : -EMSGSIZE;
}

// Handles the packets that have come whole: the messages given on, -EMSGSIZE for one dropped, or
// an error that has ended the connection
static int prv_take(struct pbl_net_mqtt *c) {
  int n = 0;

  while (c->skip == 0U) {
    size_t hdr;
    size_t rem;
    size_t total;
    bool connack;
    int ret = prv_fixed(c->rx, c->rx_len, &hdr, &rem);

    if (ret == -EAGAIN) {
      break;
    }
    if (ret != 0) {
      return prv_fail(c, ret);
    }

    total = hdr + rem;
    if (total > sizeof(c->rx)) {
      if (c->rx_len < sizeof(c->rx)) {
        break;
      }
      return prv_oversize(c, hdr, rem);
    }
    if (c->rx_len < total) {
      break;
    }

    connack = (c->rx[0] >> 4) == TYPE_CONNACK;
    ret = prv_handle(c, c->rx[0], &c->rx[hdr], rem);
    if (ret < 0) {
      return ret;
    }
    n += ret;

    memmove(c->rx, &c->rx[total], c->rx_len - total);
    c->rx_len -= total;

    // Messages of a resumed session wait until the caller has the client
    if (connack) {
      break;
    }
  }

  return n;
}

// Pings the broker when nothing has been sent for the keep alive interval, or for half of it if
// @p early, as the next call may come too late. Gives up on a broker that does not answer in an
// interval. @p wake is when it has to be called again.
static int prv_keep_alive(struct pbl_net_mqtt *c, bool early, uint64_t *wake) {
  uint64_t now = pbl_uptime_ticks();
  int ret;

  *wake = UINT64_MAX;
  if (c->keep_alive == 0U || !c->connected) {
    return 0;
  }

  if (c->pinging) {
    if (now - c->ping_at >= c->keep_alive) {
      return prv_fail(c, -ETIMEDOUT);
    }
    *wake = c->ping_at + c->keep_alive;
    return 0;
  }

  if (now - c->last_tx >= (early ? c->keep_alive / 2U : c->keep_alive)) {
    ret = prv_send_short(c, TYPE_PINGREQ << 4, 0U, false);
    if (ret != 0) {
      return ret;
    }
    c->pinging = true;
    c->ping_at = now;
    *wake = now + c->keep_alive;
    return 0;
  }

  *wake = c->last_tx + c->keep_alive;

  return 0;
}

// Takes in what comes until @p until: until a message comes, or what is awaited with @p ack
static int prv_run(struct pbl_net_mqtt *c, uint64_t until, bool ack) {
  bool early = true;
  int n = 0;

  for (;;) {
    uint64_t wake;
    int ret = prv_take(c);

    if (ret == -EMSGSIZE && ack) {
      c->dropped = true;
    } else if (ret < 0) {
      return ret;
    } else {
      n += ret;
    }
    if (c->s < 0) {
      return -ENOTCONN;
    }
    if (ack ? c->acked : n > 0) {
      return n;
    }

    // Once here, it wakes up at the interval itself
    ret = prv_keep_alive(c, early, &wake);
    if (ret != 0) {
      return ret;
    }
    early = false;

    ret = prv_recv(c, wake < until ? wake : until);
    if (ret == -EAGAIN) {
      if (pbl_uptime_ticks() >= until) {
        return ack ? -ETIMEDOUT : n;
      }
    } else if (ret < 0) {
      return ret;
    }
  }
}

static uint16_t prv_next_id(struct pbl_net_mqtt *c) {
  c->next_id = c->next_id == UINT16_MAX ? 1U : c->next_id + 1U;

  return c->next_id;
}

// Waits for the acknowledgement of type @p type for packet @p id
static int prv_wait(struct pbl_net_mqtt *c, uint8_t type, uint16_t id, uint64_t until) {
  int ret;

  c->wait_type = type;
  c->wait_id = id;
  c->acked = false;
  ret = prv_run(c, until, true);
  c->wait_type = 0U;

  return ret < 0 ? ret : 0;
}

// Calls

static int prv_usable(struct pbl_net_mqtt *c) {
  if (c->in_callback) {
    return -EBUSY;
  }

  return c->s < 0 ? -ENOTCONN : 0;
}

static bool prv_str_ok(const char *s) {
  return s != nullptr && strlen(s) <= STR_MAX;
}

static bool prv_filter_ok(const char *f) {
  size_t len;

  if (!prv_str_ok(f)) {
    return false;
  }
  len = strlen(f);
  if (len == 0U) {
    return false;
  }

  // Wildcards take whole levels, and # only the last
  for (size_t i = 0U; i < len; i++) {
    bool whole = (i == 0U || f[i - 1U] == '/') && (i + 1U == len || f[i + 1U] == '/');

    if ((f[i] == '+' && !whole) || (f[i] == '#' && (!whole || i + 1U != len))) {
      return false;
    }
  }

  return true;
}

// The time a name lookup may take, of what is left of connecting
static pbl_timeout_t prv_resolve_left(uint64_t until) {
  pbl_timeout_t left = prv_left(until);

  return left.ticks < pbl_ms_to_ticks(RESOLVE_MS) ? left : PBL_MSEC(RESOLVE_MS);
}

static int prv_address(const char *host, uint16_t port, struct pbl_net_sockaddr *addr,
                       uint64_t until) {
  int ret;

  memset(addr, 0, sizeof(*addr));
  if (pbl_net_ipv4_from_str(host, &addr->ipv4) == 0) {
    addr->family = PBL_NET_IPV4;
  } else if (pbl_net_ipv6_from_str(host, &addr->ipv6) == 0) {
    addr->family = PBL_NET_IPV6;
  } else {
    ret = pbl_net_resolve(host, PBL_NET_IPV4, addr, 1U, prv_resolve_left(until));
    if (ret <= 0 && ret != -EINVAL) {
      ret = pbl_net_resolve(host, PBL_NET_IPV6, addr, 1U, prv_resolve_left(until));
    }
    if (ret <= 0) {
      return ret < 0 ? ret : -ENOENT;
    }
  }
  addr->port = port;

  return 0;
}

static bool prv_config_ok(const struct pbl_net_mqtt_config *cfg) {
  const struct pbl_net_mqtt_message *w = cfg->will;

  if (cfg->host == nullptr || !prv_str_ok(cfg->client_id) ||
      (cfg->client_id[0] == '\0' && !cfg->clean_session)) {
    return false;
  }
  if ((cfg->username != nullptr && !prv_str_ok(cfg->username)) ||
      (cfg->password != nullptr && (cfg->username == nullptr || !prv_str_ok(cfg->password)))) {
    return false;
  }
  if (w != nullptr && (!prv_str_ok(w->topic) || !prv_topic_ok(w->topic, strlen(w->topic)) ||
                       w->len > STR_MAX || (w->payload == nullptr && w->len > 0U) || w->qos > 2U)) {
    return false;
  }
#ifndef CONFIG_NET_TLS
  if (cfg->tls != nullptr) {
    return false;
  }
#endif

  return true;
}

static int prv_send_connect(struct pbl_net_mqtt *c, uint64_t until) {
  static const uint8_t proto[] = {0x00, 0x04, 'M', 'Q', 'T', 'T', 0x04};
  const struct pbl_net_mqtt_config *cfg = c->cfg;
  const struct pbl_net_mqtt_message *w = cfg->will;
  uint8_t var[3];
  size_t rem = sizeof(proto) + sizeof(var) + 2U + strlen(cfg->client_id);
  uint8_t flags = cfg->clean_session ? CONNECT_CLEAN : 0U;
  int ret;

  if (w != nullptr) {
    flags |= CONNECT_WILL | (uint8_t)(w->qos << 3) | (w->retain ? CONNECT_RETAIN : 0U);
    rem += 2U + strlen(w->topic) + 2U + w->len;
  }
  if (cfg->username != nullptr) {
    flags |= CONNECT_USERNAME;
    rem += 2U + strlen(cfg->username);
  }
  if (cfg->password != nullptr) {
    flags |= CONNECT_PASSWORD;
    rem += 2U + strlen(cfg->password);
  }
  var[0] = flags;
  pbl_put_be16(cfg->keep_alive, &var[1]);

  ret = prv_put_fixed(c, TYPE_CONNECT << 4, rem, until);
  ret = ret != 0 ? ret : prv_put(c, proto, sizeof(proto), until);
  ret = ret != 0 ? ret : prv_put(c, var, sizeof(var), until);
  ret = ret != 0 ? ret : prv_put_str(c, cfg->client_id, strlen(cfg->client_id), until);
  if (ret == 0 && w != nullptr) {
    ret = prv_put_str(c, w->topic, strlen(w->topic), until);
    ret = ret != 0 ? ret : prv_put_str(c, w->payload, w->len, until);
  }
  if (ret == 0 && cfg->username != nullptr) {
    ret = prv_put_str(c, cfg->username, strlen(cfg->username), until);
  }
  if (ret == 0 && cfg->password != nullptr) {
    ret = prv_put_str(c, cfg->password, strlen(cfg->password), until);
  }

  return ret != 0 ? ret : prv_flush(c, until);
}

static int prv_connack_error(uint8_t code) {
  switch (code) {
    case 1U:
      return -EPROTONOSUPPORT;
    case 4U:
    case 5U:
      return -EACCES;
    default:
      return -ECONNREFUSED;
  }
}

static int prv_connect(struct pbl_net_mqtt *c, bool *session_present, uint64_t until) {
  const struct pbl_net_mqtt_config *cfg = c->cfg;
  struct pbl_net_sockaddr addr;
  uint16_t port = cfg->port != 0U ? cfg->port : (c->tls ? TLS_PORT : PORT);
  int ret;

  ret = prv_address(cfg->host, port, &addr, until);
  if (ret != 0) {
    return ret;
  }
  // Without time left the socket would only start connecting
  if (pbl_timeout_is_no_wait(prv_left(until))) {
    return -ETIMEDOUT;
  }

  c->s = pbl_net_socket((enum pbl_net_family)addr.family, PBL_NET_STREAM);
  if (c->s < 0) {
    return c->s;
  }

  ret = pbl_net_connect(c->s, &addr, prv_left(until));
  if (ret != 0) {
    return prv_fail(c, ret == -EAGAIN ? -ETIMEDOUT : ret);
  }

#ifdef CONFIG_NET_TLS
  if (c->tls) {
    ret = pbl_net_tls_connect(c->s, cfg->host, cfg->tls, prv_left(until));
    if (ret != 0) {
      return prv_fail(c, ret);
    }
  }
#endif

  ret = prv_send_connect(c, until);
  if (ret != 0) {
    return ret;
  }

  ret = prv_wait(c, TYPE_CONNACK, 0U, until);
  if (ret != 0) {
    return prv_fail(c, ret);
  }

  if ((c->ack_code & 0x7FU) != 0U) {
    return prv_fail(c, prv_connack_error(c->ack_code & 0x7FU));
  }
  if (session_present != nullptr) {
    *session_present = (c->ack_code & 0x80U) != 0U;
  }

  return 0;
}

int pbl_net_mqtt_connect(const struct pbl_net_mqtt_config *cfg, struct pbl_net_mqtt **out,
                         bool *session_present, pbl_timeout_t timeout) {
  uint64_t until = prv_until(timeout);
  struct pbl_net_mqtt *c = nullptr;
  int ret;

  if (cfg == nullptr || out == nullptr || !prv_config_ok(cfg)) {
    return -EINVAL;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_clients); i++) {
    if (!s_clients[i].used) {
      c = &s_clients[i];
      *c = (struct pbl_net_mqtt){.used = true, .s = -1};
      break;
    }
  }
  pbl_mutex_unlock(&s_lock);
  if (c == nullptr) {
    return -ENOMEM;
  }

  c->cfg = cfg;
  c->tls = cfg->tls != nullptr;
  c->keep_alive = pbl_ms_to_ticks((uint32_t)cfg->keep_alive * 1000U);

  ret = prv_connect(c, session_present, until);
  if (ret != 0) {
    (void)prv_fail(c, ret);
    c->used = false;
    return ret;
  }

  *out = c;

  return 0;
}

int pbl_net_mqtt_publish(struct pbl_net_mqtt *c, const struct pbl_net_mqtt_message *msg,
                         pbl_timeout_t timeout) {
  uint64_t until = prv_until(timeout);
  size_t topic_len;
  size_t rem;
  uint16_t id = 0U;
  uint8_t b[2];
  int ret;

  if (msg == nullptr || !prv_str_ok(msg->topic) || msg->qos > 2U ||
      (msg->payload == nullptr && msg->len > 0U)) {
    return -EINVAL;
  }
  topic_len = strlen(msg->topic);
  rem = 2U + topic_len + (msg->qos > 0U ? 2U : 0U);
  if (!prv_topic_ok(msg->topic, topic_len) || msg->len > REM_MAX - rem) {
    return -EINVAL;
  }
  rem += msg->len;

  // From the callback only what needs no answer
  if (c->in_callback && msg->qos == 0U) {
    if (c->s < 0) {
      return -ENOTCONN;
    }
  } else {
    ret = prv_usable(c);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_put_fixed(c, (uint8_t)((TYPE_PUBLISH << 4) | (msg->qos << 1) | (msg->retain ? 1U : 0U)),
                      rem, until);
  ret = ret != 0 ? ret : prv_put_str(c, msg->topic, topic_len, until);
  if (ret == 0 && msg->qos > 0U) {
    id = prv_next_id(c);
    pbl_put_be16(id, b);
    ret = prv_put(c, b, sizeof(b), until);
  }
  ret = ret != 0 ? ret : prv_put(c, msg->payload, msg->len, until);
  ret = ret != 0 ? ret : prv_flush(c, until);
  if (ret != 0 || msg->qos == 0U) {
    return ret;
  }

  return prv_wait(c, msg->qos == 1U ? TYPE_PUBACK : TYPE_PUBCOMP, id, until);
}

int pbl_net_mqtt_subscribe(struct pbl_net_mqtt *c, const char *filter, uint8_t qos,
                           pbl_timeout_t timeout) {
  uint64_t until = prv_until(timeout);
  uint16_t id;
  uint8_t b[2];
  int ret;

  if (!prv_filter_ok(filter) || qos > 2U) {
    return -EINVAL;
  }
  ret = prv_usable(c);
  if (ret != 0) {
    return ret;
  }

  id = prv_next_id(c);
  pbl_put_be16(id, b);
  ret = prv_put_fixed(c, (TYPE_SUBSCRIBE << 4) | 0x2U, 2U + 2U + strlen(filter) + 1U, until);
  ret = ret != 0 ? ret : prv_put(c, b, sizeof(b), until);
  ret = ret != 0 ? ret : prv_put_str(c, filter, strlen(filter), until);
  ret = ret != 0 ? ret : prv_put(c, &qos, 1U, until);
  ret = ret != 0 ? ret : prv_flush(c, until);
  ret = ret != 0 ? ret : prv_wait(c, TYPE_SUBACK, id, until);
  if (ret != 0) {
    return ret;
  }

  // Never more than asked for
  if (c->ack_code == SUBACK_FAILURE) {
    return -EACCES;
  }

  return c->ack_code < qos ? c->ack_code : qos;
}

int pbl_net_mqtt_unsubscribe(struct pbl_net_mqtt *c, const char *filter, pbl_timeout_t timeout) {
  uint64_t until = prv_until(timeout);
  uint16_t id;
  uint8_t b[2];
  int ret;

  if (!prv_filter_ok(filter)) {
    return -EINVAL;
  }
  ret = prv_usable(c);
  if (ret != 0) {
    return ret;
  }

  id = prv_next_id(c);
  pbl_put_be16(id, b);
  ret = prv_put_fixed(c, (TYPE_UNSUBSCRIBE << 4) | 0x2U, 2U + 2U + strlen(filter), until);
  ret = ret != 0 ? ret : prv_put(c, b, sizeof(b), until);
  ret = ret != 0 ? ret : prv_put_str(c, filter, strlen(filter), until);
  ret = ret != 0 ? ret : prv_flush(c, until);

  return ret != 0 ? ret : prv_wait(c, TYPE_UNSUBACK, id, until);
}

int pbl_net_mqtt_process(struct pbl_net_mqtt *c, pbl_timeout_t timeout) {
  int ret = prv_usable(c);

  if (ret != 0) {
    return ret;
  }
  if (c->dropped) {
    c->dropped = false;
    return -EMSGSIZE;
  }

  return prv_run(c, prv_until(timeout), false);
}

int pbl_net_mqtt_disconnect(struct pbl_net_mqtt *c) {
  int ret = 0;

  if (c->in_callback) {
    return -EBUSY;
  }

  if (c->s >= 0) {
    ret = prv_send_short(c, TYPE_DISCONNECT << 4, 0U, false);
    (void)prv_fail(c, ret);
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  c->used = false;
  pbl_mutex_unlock(&s_lock);

  return ret;
}
