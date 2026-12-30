/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/net/dns.h>
#include <pbl/net/mqtt.h>
#include <pbl/net/socket.h>
#include <pbl/util/byteorder.h>

// The MQTT client on whatever a broker sends: the first byte gives how many bytes each receive
// gives and what the client does, the rest is what the broker sends. What the client sends must
// be MQTT, and what it hands on well formed.

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
      abort();                                                                 \
    }                                                                          \
  } while (0)

#define OP_QOS2  0x01U
#define OP_REPLY 0x02U

static const uint8_t *s_in;
static size_t s_in_len;
static size_t s_chunk;
static uint8_t s_out[16384];
static size_t s_out_len;
static uint64_t s_now;
static uint8_t s_ops;
static struct pbl_net_mqtt *s_client;

[[noreturn]] void pbl_panic_bare_at(const char *filename, int line) {
  abort();
}

int pbl_mutex_lock_lr(struct pbl_mutex *m, pbl_timeout_t timeout, uintptr_t lr) {
  return 0;
}

void pbl_mutex_unlock(struct pbl_mutex *m) {
}

// Time goes on with each look, for the keep alive to come into play
uint64_t pbl_uptime_ticks(void) {
  return s_now += 50U;
}

pbl_tick_t pbl_ms_to_ticks(uint32_t ms) {
  return ms;
}

int pbl_net_resolve(const char *name, enum pbl_net_family family, struct pbl_net_sockaddr *addrs,
                    size_t max, pbl_timeout_t timeout) {
  return -ENOENT;
}

int pbl_net_socket(enum pbl_net_family family, enum pbl_net_sock_type type) {
  return 3;
}

int pbl_net_connect(int s, const struct pbl_net_sockaddr *addr, pbl_timeout_t timeout) {
  return 0;
}

int pbl_net_send(int s, const void *data, size_t len, pbl_timeout_t timeout) {
  size_t n = len < sizeof(s_out) - s_out_len ? len : sizeof(s_out) - s_out_len;

  memcpy(&s_out[s_out_len], data, n);
  s_out_len += n;

  return (int)len;
}

// The input in pieces, a pause after each, then the end of the stream
int pbl_net_recv(int s, void *buf, size_t len, pbl_timeout_t timeout) {
  static bool paused;
  size_t n = len < s_chunk ? len : s_chunk;

  if (s_in_len > 0U && !paused) {
    paused = true;
    return -EAGAIN;
  }
  paused = false;

  n = n < s_in_len ? n : s_in_len;
  memcpy(buf, s_in, n);
  s_in += n;
  s_in_len -= n;

  return (int)n;
}

int pbl_net_close(int s) {
  return 0;
}

static void prv_on_message(const struct pbl_net_mqtt_message *msg, void *user) {
  size_t len = strlen(msg->topic);

  CHECK(len > 0U && strpbrk(msg->topic, "+#") == nullptr);
  CHECK(msg->qos <= 2U);
  CHECK(msg->len <= CONFIG_NET_MQTT_RX_LEN);
  if (msg->len > 0U) {
    volatile uint8_t last = ((const uint8_t *)msg->payload)[msg->len - 1U];
    (void)last;
  }

  CHECK(pbl_net_mqtt_subscribe(s_client, "a", 0U, PBL_NO_WAIT) == -EBUSY);
  CHECK(pbl_net_mqtt_process(s_client, PBL_NO_WAIT) == -EBUSY);
  if ((s_ops & OP_REPLY) != 0U) {
    int ret = pbl_net_mqtt_publish(
        s_client, &(struct pbl_net_mqtt_message){.topic = "reply", .payload = "x", .len = 1U},
        PBL_NO_WAIT);

    CHECK(ret == 0 || ret == -ENOTCONN);
  }
}

// What the client sent: whole packets of a client, the first a CONNECT
static void prv_check_out(void) {
  size_t off = 0U;
  bool first = true;

  while (off < s_out_len) {
    uint8_t type = s_out[off] >> 4;
    uint8_t flags = s_out[off] & 0xFU;
    size_t rem = 0U;
    size_t i = 1U;

    CHECK(first == (type == 1U));
    CHECK(type == 1U || type == 3U || (type >= 4U && type <= 8U) || type == 10U || type == 12U ||
          type == 14U);
    CHECK(type == 3U || flags == ((type == 6U || type == 8U || type == 10U) ? 2U : 0U));
    do {
      CHECK(off + i < s_out_len && i <= 4U);
      rem |= (size_t)(s_out[off + i] & 0x7FU) << (7U * (i - 1U));
    } while ((s_out[off + i++] & 0x80U) != 0U);
    off += i + rem;
    CHECK(off <= s_out_len);
    first = false;
  }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static const struct pbl_net_mqtt_message will =
      {.topic = "w/t", .payload = "gone", .len = 4U, .qos = 1U, .retain = true};
  const struct pbl_net_mqtt_config cfg = {
    .host = "192.0.2.1",
    .client_id = "fuzz",
    .username = "u",
    .password = "p",
    .keep_alive = 1U,
    .will = &will,
    .on_message = prv_on_message,
  };
  bool session;
  int ret;

  if (size < 1U) {
    return 0;
  }

  s_chunk = 1U + (data[0] >> 2);
  s_ops = data[0] & 3U;
  s_in = &data[1];
  s_in_len = size - 1U;
  s_out_len = 0U;

  ret = pbl_net_mqtt_connect(&cfg, &s_client, &session, PBL_SEC(1));
  CHECK(ret == 0 || ret == -EPROTO || ret == -ECONNRESET || ret == -ETIMEDOUT ||
        ret == -ECONNREFUSED || ret == -EACCES || ret == -EPROTONOSUPPORT);

  if (ret == 0) {
    ret = pbl_net_mqtt_subscribe(s_client, "s/+/#", 2U, PBL_SEC(1));
    CHECK(ret <= 2 && ret != -EINVAL);
    ret = pbl_net_mqtt_publish(s_client,
                               &(struct pbl_net_mqtt_message){
                                 .topic = "p",
                                 .payload = "data",
                                 .len = 4U,
                                 .qos = (s_ops & OP_QOS2) != 0U ? 2U : 1U,
                               },
                               PBL_SEC(1));
    CHECK(ret != -EINVAL);
    do {
      ret = pbl_net_mqtt_process(s_client, PBL_SEC(1));
    } while (ret >= 0 || ret == -EMSGSIZE);
    CHECK(ret == -EPROTO || ret == -ECONNRESET || ret == -ETIMEDOUT || ret == -ENOTCONN ||
          ret == -EMSGSIZE);
    CHECK(pbl_net_mqtt_process(s_client, PBL_NO_WAIT) == -ENOTCONN);
    (void)pbl_net_mqtt_disconnect(s_client);
  }

  prv_check_out();

  return 0;
}
