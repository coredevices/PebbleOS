/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#define FAKE_SOCK_TLS

#include "fake_sock.h"

#include <string.h>

#include <pbl/net/mqtt.h>

#define TIMEOUT PBL_SEC(5)
#define SEC     ((uint64_t)PBL_TICK_HZ)

static struct pbl_net_mqtt *s_c;
static struct pbl_net_mqtt_config s_cfg;
static size_t s_tx_pos;

// Messages given to the callback
static int s_num_msgs;
static char s_topic[64];
static uint8_t s_payload[128];
static size_t s_payload_len;
static uint8_t s_qos;
static bool s_retain;
static void (*s_in_callback)(void);

static void prv_on_message(const struct pbl_net_mqtt_message *msg, void *user) {
  pbl_test_assert_ptr_eq(user, &s_cfg);
  s_num_msgs++;
  (void)snprintf(s_topic, sizeof(s_topic), "%s", msg->topic);
  pbl_test_assert(msg->len <= sizeof(s_payload));
  memcpy(s_payload, msg->payload, msg->len);
  s_payload_len = msg->len;
  s_qos = msg->qos;
  s_retain = msg->retain;
  if (s_in_callback != nullptr) {
    s_in_callback();
  }
}

// The next bytes sent are @p len bytes of @p expect
static void prv_expect_tx(const void *expect, size_t len) {
  pbl_test_assert_msg(s_tx_pos + len <= s_fs[0].tx_len, "%zu bytes sent, %zu expected",
                      s_fs[0].tx_len - s_tx_pos, len);
  pbl_test_assert_mem_eq(&s_fs[0].tx[s_tx_pos], expect, len);
  s_tx_pos += len;
}

#define EXPECT_TX(...)                         \
  do {                                         \
    static const uint8_t _b[] = {__VA_ARGS__}; \
    prv_expect_tx(_b, sizeof(_b));             \
  } while (0)

static void prv_expect_no_tx(void) {
  pbl_test_assert_eq(s_fs[0].tx_len, s_tx_pos);
}

#define RX(...)                                \
  do {                                         \
    static const uint8_t _b[] = {__VA_ARGS__}; \
    fake_sock_rx(0, _b, sizeof(_b));           \
  } while (0)

#define RX_AT(at, ...)                         \
  do {                                         \
    static const uint8_t _b[] = {__VA_ARGS__}; \
    fake_sock_rx_at(0, (at), _b, sizeof(_b));  \
  } while (0)

// Queues a PUBLISH of the broker
static void prv_rx_publish(uint8_t flags, const char *topic, uint16_t id, const void *payload,
                           size_t len) {
  uint8_t b[256];
  size_t tlen = strlen(topic);
  uint8_t qos = (flags >> 1) & 0x3U;
  size_t rem = 2U + tlen + (qos > 0U ? 2U : 0U) + len;
  size_t n = 0U;

  b[n++] = (uint8_t)(0x30U | flags);
  b[n++] = (uint8_t)(rem & 0x7FU) | (rem > 127U ? 0x80U : 0U);
  if (rem > 127U) {
    b[n++] = (uint8_t)(rem >> 7);
  }
  b[n++] = (uint8_t)(tlen >> 8);
  b[n++] = (uint8_t)tlen;
  memcpy(&b[n], topic, tlen);
  n += tlen;
  if (qos > 0U) {
    b[n++] = (uint8_t)(id >> 8);
    b[n++] = (uint8_t)id;
  }
  pbl_test_assert(n + len <= sizeof(b));
  memcpy(&b[n], payload, len);
  fake_sock_rx(0, b, n + len);
}

PBL_TEST_SETUP(net_mqtt) {
  fake_sock_reset();
  s_c = nullptr;
  s_tx_pos = 0U;
  s_num_msgs = 0;
  s_topic[0] = '\0';
  s_payload_len = 0U;
  s_in_callback = nullptr;
  s_cfg = (struct pbl_net_mqtt_config){
    .host = "192.0.2.1",
    .client_id = "dev",
    .clean_session = true,
    .on_message = prv_on_message,
    .user = &s_cfg,
  };
}

PBL_TEST_TEARDOWN(net_mqtt) {
  if (s_c != nullptr) {
    (void)pbl_net_mqtt_disconnect(s_c);
  }
  pbl_test_assert(fake_sock_all_closed());
}

// Connects with s_cfg, the broker accepting it
static void prv_connect(void) {
  RX(0x20, 0x02, 0x00, 0x00);
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &s_c, nullptr, TIMEOUT), 0);
  // The CONNECT, checked by the tests that care for it
  s_tx_pos = s_fs[0].tx_len;
}

// Connection

PBL_TEST(net_mqtt, connect) {
  bool sp = true;

  s_cfg.keep_alive = 60U;
  RX(0x20, 0x02, 0x00, 0x00);

  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &s_c, &sp, TIMEOUT), 0);
  pbl_test_assert(!sp);
  EXPECT_TX(0x10, 15, 0, 4, 'M', 'Q', 'T', 'T', 4, 0x02, 0, 60, 0, 3, 'd', 'e', 'v');
  prv_expect_no_tx();
  pbl_test_assert_eq(s_fake_connects[0].port, 1883U);
  pbl_test_assert_mem_eq(s_fake_connects[0].ipv4.b, ((uint8_t[]){192, 0, 2, 1}), 4);

  pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), 0);
  s_c = nullptr;
  EXPECT_TX(0xE0, 0x00);
  pbl_test_assert_eq(s_fs[0].closes, 1);
}

PBL_TEST(net_mqtt, connect_with_everything) {
  static const struct pbl_net_mqtt_message will =
      {.topic = "w/t", .payload = "bye", .len = 3U, .qos = 1U, .retain = true};
  bool sp = false;

  s_cfg = (struct pbl_net_mqtt_config){
    .host = "2001:db8::5",
    .port = 1999U,
    .client_id = "id",
    .username = "u",
    .password = "pw",
    .keep_alive = 0x1234U,
    .will = &will,
  };
  RX(0x20, 0x02, 0x01, 0x00);

  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &s_c, &sp, TIMEOUT), 0);
  pbl_test_assert(sp);
  EXPECT_TX(0x10, 31, 0, 4, 'M', 'Q', 'T', 'T', 4, 0xEC, 0x12, 0x34, 0, 2, 'i', 'd', 0, 3, 'w', '/',
            't', 0, 3, 'b', 'y', 'e', 0, 1, 'u', 0, 2, 'p', 'w');
  pbl_test_assert_eq(s_fake_connects[0].family, PBL_NET_IPV6);
  pbl_test_assert_eq(s_fake_connects[0].port, 1999U);
}

PBL_TEST(net_mqtt, connect_by_name) {
  s_cfg.host = "broker.example";
  fake_sock_resolve(PBL_NET_IPV4, -ENOENT);
  fake_sock_resolve(PBL_NET_IPV6, 1);

  prv_connect();
  pbl_test_assert_str_eq(s_fake_resolved, "broker.example");
  pbl_test_assert_eq(s_fake_num_resolves, 2);
  pbl_test_assert_eq(s_fake_connects[0].family, PBL_NET_IPV6);
  pbl_test_assert_eq(s_fake_connects[0].port, 1883U);
}

PBL_TEST(net_mqtt, connect_name_errors) {
  struct pbl_net_mqtt *c = nullptr;

  s_cfg.host = "broker.example";
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -ENOENT);

  fake_sock_resolve(PBL_NET_IPV4, -EINVAL);
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(s_fake_num_resolves, 3);

  fake_sock_resolve(PBL_NET_IPV4, -EAGAIN);
  fake_sock_resolve(PBL_NET_IPV6, -EAGAIN);
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -EAGAIN);
  pbl_test_assert(c == nullptr);
}

PBL_TEST(net_mqtt, connect_name_in_time) {
  struct pbl_net_mqtt *c = nullptr;

  // Lookups have the time of connecting, not one of their own
  s_cfg.host = "broker.example";
  s_fake_resolve_ticks = PBL_SEC(1).ticks;
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, PBL_SEC(2)), -ENOENT);
  pbl_test_assert_eq(s_fake_num_resolves, 2);
  pbl_test_assert_eq(s_fake_resolve_timeout, PBL_SEC(2).ticks);

  // Nothing is connected to once it is up
  fake_sock_resolve(PBL_NET_IPV4, 1);
  s_fake_resolve_ticks = PBL_SEC(2).ticks;
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, PBL_SEC(2)), -ETIMEDOUT);
  pbl_test_assert_eq(s_fake_num_connects, 0U);
  pbl_test_assert(c == nullptr);
}

PBL_TEST(net_mqtt, bad_configs) {
  static const struct pbl_net_mqtt_message wild = {.topic = "a/+"};
  static const struct pbl_net_mqtt_message qos3 = {.topic = "a", .qos = 3U};
  static const struct pbl_net_mqtt_message no_payload = {.topic = "a", .len = 1U};
  static const struct pbl_net_mqtt_message no_topic = {0};
  static const struct pbl_net_mqtt_message empty_topic = {.topic = ""};
  const struct pbl_net_mqtt_config cfgs[] = {
    {.client_id = "a", .clean_session = true},
    {.host = "h", .clean_session = true},
    {.host = "h", .client_id = ""},
    {.host = "h", .client_id = "a", .password = "p"},
    {.host = "h", .client_id = "a", .will = &wild},
    {.host = "h", .client_id = "a", .will = &qos3},
    {.host = "h", .client_id = "a", .will = &no_payload},
    {.host = "h", .client_id = "a", .will = &no_topic},
    {.host = "h", .client_id = "a", .will = &empty_topic},
  };
  struct pbl_net_mqtt *c = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cfgs); i++) {
    pbl_test_assert_msg(pbl_net_mqtt_connect(&cfgs[i], &c, nullptr, TIMEOUT) == -EINVAL, "case %zu",
                        i);
  }
  pbl_test_assert_eq(pbl_net_mqtt_connect(nullptr, &c, nullptr, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, nullptr, nullptr, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(s_fake_num_connects, 0U);
}

PBL_TEST(net_mqtt, empty_client_id_for_a_clean_session) {
  s_cfg.client_id = "";

  prv_connect();
  pbl_test_assert_eq(s_fs[0].tx[1], 12U);
}

PBL_TEST(net_mqtt, refused) {
  static const struct {
    uint8_t code;
    int ret;
  } cases[] = {
    {1U, -EPROTONOSUPPORT}, {2U, -ECONNREFUSED}, {3U, -ECONNREFUSED}, {4U, -EACCES}, {5U, -EACCES},
  };
  struct pbl_net_mqtt *c = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    const uint8_t connack[] = {0x20, 0x02, 0x00, cases[i].code};

    fake_sock_reset();
    fake_sock_rx(0, connack, sizeof(connack));
    pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), cases[i].ret);
    pbl_test_assert(fake_sock_all_closed());
  }

  // The client was given back each time
  fake_sock_reset();
  prv_connect();
}

PBL_TEST(net_mqtt, bad_connacks) {
  static const uint8_t cases[][7] = {
    // Length, then bytes
    {5, 0x20, 0x03, 0x00, 0x00, 0x00},
    {4, 0x20, 0x02, 0x02, 0x00},
    {4, 0x20, 0x02, 0x01, 0x02},
    {4, 0x20, 0x02, 0x00, 0x06},
    {4, 0x21, 0x02, 0x00, 0x00},
    // Something else first
    {4, 0x90, 0x02, 0x00, 0x01},
    {4, 0x30, 0x02, 0x00, 0x00},
    // A remaining length that does not end
    {6, 0x20, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F},
  };
  struct pbl_net_mqtt *c = nullptr;

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    fake_sock_reset();
    fake_sock_rx(0, &cases[i][1], cases[i][0]);
    pbl_test_assert_msg(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT) == -EPROTO, "case %zu",
                        i);
    pbl_test_assert(fake_sock_all_closed());
  }
}

PBL_TEST(net_mqtt, connect_errors) {
  struct pbl_net_mqtt *c = nullptr;

  // The broker closes, or does not answer
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -ECONNRESET);

  fake_sock_reset();
  s_fs[0].rx_end = -EAGAIN;
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -ETIMEDOUT);
  pbl_test_assert_eq(s_fake_ticks, 1000U + TIMEOUT.ticks);

  fake_sock_reset();
  s_fs[0].rx_end = -ENETDOWN;
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -ENETDOWN);

  fake_sock_reset();
  fake_sock_connect_ret(-EAGAIN);
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -ETIMEDOUT);

  fake_sock_reset();
  fake_sock_connect_ret(-ECONNREFUSED);
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -ECONNREFUSED);

  fake_sock_reset();
  s_fake_socket_err = -EMFILE;
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -EMFILE);

  // The CONNECT does not go
  fake_sock_reset();
  s_fs[0].tx_err = -EAGAIN;
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -ETIMEDOUT);

  fake_sock_reset();
  s_fs[0].tx_err = -EPIPE;
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -EPIPE);
  pbl_test_assert(c == nullptr);
}

PBL_TEST(net_mqtt, clients_run_out) {
  struct pbl_net_mqtt *c = nullptr;

  prv_connect();
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -ENOMEM);
}

PBL_TEST(net_mqtt, sent_in_pieces) {
  s_fs[0].tx_max = 3U;
  prv_connect();
  pbl_test_assert_eq(s_fs[0].tx_len, 17U);
}

PBL_TEST(net_mqtt, connack_byte_by_byte) {
  fake_sock_rx_split(0, "\x20\x02\x01", 1U);
  fake_sock_rx(0, "\x00", 1U);

  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &s_c, nullptr, TIMEOUT), 0);
}

PBL_TEST(net_mqtt, tls) {
  static const struct pbl_net_tls_creds creds = {.ca = (const uint8_t *)"ca", .ca_len = 3U};

  s_cfg.tls = &creds;
  prv_connect();
  pbl_test_assert_eq(s_fake_connects[0].port, 8883U);
  pbl_test_assert_str_eq(s_fake_tls_host, "192.0.2.1");
  pbl_test_assert_ptr_eq(s_fake_tls_creds, &creds);
  pbl_test_assert(s_fs[0].tls);

  RX(0x40, 0x02, 0x00, 0x01);
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "t", .qos = 1U}, TIMEOUT),
      0);
  pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), 0);
  s_c = nullptr;

  // A session that does not start
  struct pbl_net_mqtt *c = nullptr;

  fake_sock_reset();
  s_fake_tls_ret = -EACCES;
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -EACCES);
}

// Publishing

PBL_TEST(net_mqtt, publish_qos0) {
  prv_connect();

  pbl_test_assert_eq(pbl_net_mqtt_publish(s_c,
                                          &(struct pbl_net_mqtt_message){
                                            .topic = "a/b",
                                            .payload = "hi",
                                            .len = 2U,
                                            .retain = true
                                          },
                                          TIMEOUT),
                     0);
  EXPECT_TX(0x31, 7, 0, 3, 'a', '/', 'b', 'h', 'i');

  // Without a payload
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "x"}, TIMEOUT), 0);
  EXPECT_TX(0x30, 3, 0, 1, 'x');
  prv_expect_no_tx();
}

PBL_TEST(net_mqtt, publish_qos1) {
  prv_connect();
  // An acknowledgement of another one first, which does not count
  RX(0x40, 0x02, 0x00, 0x09);
  RX(0x40, 0x02, 0x00, 0x01);

  pbl_test_assert_eq(
      pbl_net_mqtt_publish(
          s_c, &(struct pbl_net_mqtt_message){.topic = "t", .payload = "p", .len = 1U, .qos = 1U},
          TIMEOUT),
      0);
  EXPECT_TX(0x32, 6, 0, 1, 't', 0, 1, 'p');

  // Identifiers go on
  RX(0x40, 0x02, 0x00, 0x02);
  pbl_test_assert_eq(pbl_net_mqtt_publish(
                         s_c, &(struct pbl_net_mqtt_message){.topic = "t", .qos = 1U}, PBL_FOREVER),
                     0);
  EXPECT_TX(0x32, 5, 0, 1, 't', 0, 2);
}

PBL_TEST(net_mqtt, publish_qos2) {
  prv_connect();
  RX(0x50, 0x02, 0x00, 0x01);
  RX(0x70, 0x02, 0x00, 0x01);

  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "t", .qos = 2U}, TIMEOUT),
      0);
  EXPECT_TX(0x34, 5, 0, 1, 't', 0, 1);
  // Released on PUBREC
  EXPECT_TX(0x62, 2, 0, 1);
  prv_expect_no_tx();

  // A PUBREC no longer awaited is released too
  RX(0x50, 0x02, 0x00, 0x07);
  s_fs[0].rx_end = -EAGAIN;
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 0);
  EXPECT_TX(0x62, 2, 0, 7);
}

PBL_TEST(net_mqtt, publish_long) {
  static uint8_t payload[600];

  for (size_t i = 0U; i < sizeof(payload); i++) {
    payload[i] = (uint8_t)i;
  }
  prv_connect();

  pbl_test_assert_eq(pbl_net_mqtt_publish(s_c,
                                          &(struct pbl_net_mqtt_message){
                                            .topic = "big",
                                            .payload = payload,
                                            .len = sizeof(payload)
                                          },
                                          TIMEOUT),
                     0);
  // Remaining length 605 in two bytes
  EXPECT_TX(0x30, 0xDD, 0x04, 0, 3, 'b', 'i', 'g');
  prv_expect_tx(payload, sizeof(payload));
}

PBL_TEST(net_mqtt, publish_errors) {
  prv_connect();

  static const struct pbl_net_mqtt_message bad[] = {
    {.topic = nullptr},        {.topic = ""},
    {.topic = "a/#"},          {.topic = "a/+/b"},
    {.topic = "a", .qos = 3U}, {.topic = "a", .len = 1U},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(bad); i++) {
    pbl_test_assert_msg(pbl_net_mqtt_publish(s_c, &bad[i], TIMEOUT) == -EINVAL, "case %zu", i);
  }
  pbl_test_assert_eq(pbl_net_mqtt_publish(s_c, nullptr, TIMEOUT), -EINVAL);
  prv_expect_no_tx();

  // No acknowledgement
  s_fs[0].rx_end = -EAGAIN;
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "t", .qos = 1U}, TIMEOUT),
      -ETIMEDOUT);
  // The connection stays
  pbl_test_assert(s_fs[0].open);

  // A send that fails ends the connection
  s_fs[0].tx_err = -EPIPE;
  s_fs[0].tx_fail_at = s_fs[0].tx_len;
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "t"}, TIMEOUT), -EPIPE);
  pbl_test_assert(!s_fs[0].open);
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "t"}, TIMEOUT), -ENOTCONN);
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), -ENOTCONN);
  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, "t", 0U, TIMEOUT), -ENOTCONN);
  pbl_test_assert_eq(pbl_net_mqtt_unsubscribe(s_c, "t", TIMEOUT), -ENOTCONN);

  // Released all the same
  pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), 0);
  s_c = nullptr;
}

PBL_TEST(net_mqtt, long_payload_send_fails) {
  static uint8_t payload[600];

  prv_connect();
  s_fs[0].tx_err = -ECONNRESET;
  s_fs[0].tx_fail_at = s_fs[0].tx_len;

  pbl_test_assert_eq(pbl_net_mqtt_publish(s_c,
                                          &(struct pbl_net_mqtt_message){
                                            .topic = "big",
                                            .payload = payload,
                                            .len = sizeof(payload)
                                          },
                                          TIMEOUT),
                     -ECONNRESET);
}

PBL_TEST(net_mqtt, connection_ends_while_waiting) {
  prv_connect();

  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "t", .qos = 1U}, TIMEOUT),
      -ECONNRESET);
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), -ENOTCONN);
}

// Subscriptions

PBL_TEST(net_mqtt, subscribe) {
  prv_connect();

  RX(0x90, 0x03, 0x00, 0x01, 0x01);
  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, "a/+/#", 2U, TIMEOUT), 1);
  EXPECT_TX(0x82, 10, 0, 1, 0, 5, 'a', '/', '+', '/', '#', 2);

  // Never more than asked for
  RX(0x90, 0x03, 0x00, 0x02, 0x02);
  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, "#", 1U, TIMEOUT), 1);
  EXPECT_TX(0x82, 6, 0, 2, 0, 1, '#', 1);

  RX(0x90, 0x03, 0x00, 0x03, 0x80);
  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, "+", 0U, TIMEOUT), -EACCES);
  EXPECT_TX(0x82, 6, 0, 3, 0, 1, '+', 0);

  RX(0xB0, 0x02, 0x00, 0x04);
  pbl_test_assert_eq(pbl_net_mqtt_unsubscribe(s_c, "a/+/#", TIMEOUT), 0);
  EXPECT_TX(0xA2, 9, 0, 4, 0, 5, 'a', '/', '+', '/', '#');
  prv_expect_no_tx();
}

PBL_TEST(net_mqtt, bad_filters) {
  static const char *const filters[] = {"", "a+", "a/b+", "+a", "a/#/b", "#a", "a#"};

  prv_connect();

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(filters); i++) {
    pbl_test_assert_msg(pbl_net_mqtt_subscribe(s_c, filters[i], 0U, TIMEOUT) == -EINVAL, "%s",
                        filters[i]);
    pbl_test_assert_msg(pbl_net_mqtt_unsubscribe(s_c, filters[i], TIMEOUT) == -EINVAL, "%s",
                        filters[i]);
  }
  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, nullptr, 0U, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, "a", 3U, TIMEOUT), -EINVAL);
  prv_expect_no_tx();
}

PBL_TEST(net_mqtt, bad_subacks) {
  static const uint8_t cases[][5] = {
    {0x90, 0x02, 0x00, 0x01},
    {0x90, 0x03, 0x00, 0x01, 0x03},
    {0x91, 0x03, 0x00, 0x01, 0x00},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    fake_sock_reset();
    prv_connect();
    fake_sock_rx(0, cases[i], cases[i][1] + 2U);
    pbl_test_assert_msg(pbl_net_mqtt_subscribe(s_c, "t", 0U, TIMEOUT) == -EPROTO, "case %zu", i);
    pbl_test_assert(!s_fs[0].open);
    pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), 0);
    s_c = nullptr;
  }
}

// Taking messages in

PBL_TEST(net_mqtt, receive_qos0) {
  prv_connect();
  prv_rx_publish(0x1U, "s/1", 0U, "21.5", 4U);

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 1);
  pbl_test_assert_eq(s_num_msgs, 1);
  pbl_test_assert_str_eq(s_topic, "s/1");
  pbl_test_assert_eq(s_payload_len, 4U);
  pbl_test_assert_mem_eq(s_payload, "21.5", 4);
  pbl_test_assert_eq(s_qos, 0U);
  pbl_test_assert(s_retain);
  prv_expect_no_tx();

  // Nothing more comes
  s_fs[0].rx_end = -EAGAIN;
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_SEC(1)), 0);
}

PBL_TEST(net_mqtt, receive_several_at_once) {
  prv_connect();
  // Both in one piece
  RX(0x30, 0x04, 0x00, 0x01, 'a', '1', 0x30, 0x04, 0x00, 0x01, 'b', '2');

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 2);
  pbl_test_assert_eq(s_num_msgs, 2);
  pbl_test_assert_str_eq(s_topic, "b");
}

PBL_TEST(net_mqtt, receive_byte_by_byte) {
  static const uint8_t b[] = {0x30, 0x08, 0x00, 0x03, 't', '/', 'x', 'a', 'b', 'c'};

  prv_connect();
  for (size_t i = 0U; i < sizeof(b); i++) {
    fake_sock_rx(0, &b[i], 1U);
  }

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 1);
  pbl_test_assert_str_eq(s_topic, "t/x");
  pbl_test_assert_mem_eq(s_payload, "abc", 3);
}

PBL_TEST(net_mqtt, receive_qos1) {
  prv_connect();
  prv_rx_publish(0x2U, "t", 0x1234U, "x", 1U);

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 1);
  pbl_test_assert_eq(s_qos, 1U);
  EXPECT_TX(0x40, 0x02, 0x12, 0x34);
}

PBL_TEST(net_mqtt, receive_qos2) {
  prv_connect();
  prv_rx_publish(0x4U, "t", 5U, "x", 1U);
  // Sent again before it is released: given on once
  prv_rx_publish(0xCU, "t", 5U, "x", 1U);
  RX(0x62, 0x02, 0x00, 0x05);
  // Released, the identifier is for a new message
  prv_rx_publish(0x4U, "t", 5U, "y", 1U);

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 1);
  EXPECT_TX(0x50, 0x02, 0x00, 0x05);
  pbl_test_assert_eq(s_qos, 2U);
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 1);
  EXPECT_TX(0x50, 0x02, 0x00, 0x05);
  EXPECT_TX(0x70, 0x02, 0x00, 0x05);
  EXPECT_TX(0x50, 0x02, 0x00, 0x05);
  pbl_test_assert_eq(s_num_msgs, 2);
  pbl_test_assert_mem_eq(s_payload, "y", 1);

  // A release of what is not held is completed all the same
  RX(0x62, 0x02, 0x00, 0x09);
  s_fs[0].rx_end = -EAGAIN;
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 0);
  EXPECT_TX(0x70, 0x02, 0x00, 0x09);
}

PBL_TEST(net_mqtt, receive_qos2_held_ones_run_out) {
  prv_connect();
  // More unreleased than are held: the oldest is forgotten
  for (uint16_t id = 1U; id <= 9U; id++) {
    prv_rx_publish(0x4U, "t", id, "", 0U);
  }
  prv_rx_publish(0x4U, "t", 1U, "", 0U);
  prv_rx_publish(0x4U, "t", 9U, "", 0U);
  s_fs[0].rx_end = -EAGAIN;

  for (int i = 0; i < 10; i++) {
    pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 1);
  }
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 0);
  pbl_test_assert_eq(s_num_msgs, 10);
}

PBL_TEST(net_mqtt, receive_without_callback) {
  s_cfg.on_message = nullptr;
  prv_connect();
  prv_rx_publish(0x2U, "t", 3U, "x", 1U);
  s_fs[0].rx_end = -EAGAIN;

  // Taken in and acknowledged, though nobody is given it
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 0);
  EXPECT_TX(0x40, 0x02, 0x00, 0x03);
}

PBL_TEST(net_mqtt, session_messages_wait_for_the_caller) {
  bool sp = false;

  RX(0x20, 0x02, 0x01, 0x00);
  prv_rx_publish(0U, "q", 0U, "1", 1U);
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &s_c, &sp, TIMEOUT), 0);
  pbl_test_assert(sp);
  pbl_test_assert_eq(s_num_msgs, 0);

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 1);
  pbl_test_assert_str_eq(s_topic, "q");
}

PBL_TEST(net_mqtt, session_messages_in_the_connack_piece) {
  uint8_t b[] = {0x20, 0x02, 0x01, 0x00, 0x30, 0x04, 0x00, 0x01, 'q', '1'};

  fake_sock_rx(0, b, sizeof(b));
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &s_c, nullptr, TIMEOUT), 0);
  pbl_test_assert_eq(s_num_msgs, 0);

  s_fs[0].rx_end = -EAGAIN;
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 1);
  pbl_test_assert_eq(s_num_msgs, 1);
}

PBL_TEST(net_mqtt, message_while_waiting) {
  prv_connect();
  prv_rx_publish(0U, "m", 0U, "v", 1U);
  RX(0x90, 0x03, 0x00, 0x01, 0x00);

  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, "m", 0U, TIMEOUT), 0);
  pbl_test_assert_eq(s_num_msgs, 1);
}

PBL_TEST(net_mqtt, malformed_packets) {
  static const uint8_t cases[][8] = {
    // Length, then bytes
    {4, 0x20, 0x02, 0x00, 0x00},
    {4, 0x41, 0x02, 0x00, 0x01},
    {5, 0x40, 0x03, 0x00, 0x01, 0x00},
    {5, 0x70, 0x03, 0x00, 0x01, 0x00},
    {5, 0xB0, 0x03, 0x00, 0x01, 0x00},
    {5, 0x50, 0x03, 0x00, 0x01, 0x00},
    {4, 0x60, 0x02, 0x00, 0x01},
    {5, 0x62, 0x03, 0x00, 0x01, 0x00},
    {3, 0xD0, 0x01, 0x00},
    {2, 0xF0, 0x00},
    {2, 0x00, 0x00},
    {2, 0xC0, 0x00},
    // PUBLISH at QoS 3, without a topic length, with a wildcard, with identifier 0, cut short
    {5, 0x36, 0x03, 0x00, 0x01, 't'},
    {3, 0x30, 0x01, 0x00},
    {5, 0x30, 0x03, 0x00, 0x01, '#'},
    {7, 0x32, 0x05, 0x00, 0x01, 't', 0x00, 0x00},
    {6, 0x32, 0x04, 0x00, 0x01, 't', 0x00},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    fake_sock_reset();
    prv_connect();
    fake_sock_rx(0, &cases[i][1], cases[i][0]);
    pbl_test_assert_msg(pbl_net_mqtt_process(s_c, TIMEOUT) == -EPROTO, "case %zu", i);
    pbl_test_assert(!s_fs[0].open);
    pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), -ENOTCONN);
    pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), 0);
    s_c = nullptr;
  }
}

PBL_TEST(net_mqtt, stream_ends) {
  prv_connect();

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), -ECONNRESET);
  pbl_test_assert(!s_fs[0].open);
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), -ENOTCONN);
}

// Messages longer than what is taken

PBL_TEST(net_mqtt, oversized_message_dropped) {
  static uint8_t big[100];

  memset(big, 'z', sizeof(big));
  prv_connect();
  prv_rx_publish(0x2U, "t", 7U, big, sizeof(big));
  prv_rx_publish(0U, "n", 0U, "ok", 2U);

  // Acknowledged, then skipped
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), -EMSGSIZE);
  EXPECT_TX(0x40, 0x02, 0x00, 0x07);
  pbl_test_assert_eq(s_num_msgs, 0);
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 1);
  pbl_test_assert_str_eq(s_topic, "n");
}

PBL_TEST(net_mqtt, oversized_message_while_waiting) {
  static uint8_t big[100];

  prv_connect();
  prv_rx_publish(0U, "t", 0U, big, sizeof(big));
  RX(0x40, 0x02, 0x00, 0x01);

  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "t", .qos = 1U}, TIMEOUT),
      0);
  // Reported by the next call
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), -EMSGSIZE);
  s_fs[0].rx_end = -EAGAIN;
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 0);
}

PBL_TEST(net_mqtt, oversized_topic) {
  char topic[100];

  memset(topic, 't', sizeof(topic) - 1U);
  topic[sizeof(topic) - 1U] = '\0';
  prv_connect();
  prv_rx_publish(0U, topic, 0U, "", 0U);

  // Not even the topic fits: the connection ends
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), -EMSGSIZE);
  pbl_test_assert(!s_fs[0].open);
}

PBL_TEST(net_mqtt, oversized_topic_while_waiting) {
  char topic[100];

  memset(topic, 't', sizeof(topic) - 1U);
  topic[sizeof(topic) - 1U] = '\0';
  prv_connect();
  prv_rx_publish(0U, topic, 0U, "", 0U);

  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, "t", 0U, TIMEOUT), -ENOTCONN);
  pbl_test_assert(!s_fs[0].open);
}

PBL_TEST(net_mqtt, oversized_other_packets) {
  static const uint8_t suback[] = {0x90, 0x7F};
  static uint8_t pad[127];

  prv_connect();
  fake_sock_rx(0, suback, sizeof(suback));
  fake_sock_rx(0, pad, sizeof(pad));

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), -EPROTO);
  pbl_test_assert(!s_fs[0].open);

  // A message before the CONNACK
  struct pbl_net_mqtt *c = nullptr;

  pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), 0);
  s_c = nullptr;
  fake_sock_reset();
  prv_rx_publish(0U, "t", 0U, pad, 80U);
  pbl_test_assert_eq(pbl_net_mqtt_connect(&s_cfg, &c, nullptr, TIMEOUT), -EPROTO);
}

// Calls from the callback

static void prv_reenter(void) {
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "echo"}, TIMEOUT), 0);
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "e", .qos = 1U}, TIMEOUT),
      -EBUSY);
  pbl_test_assert_eq(pbl_net_mqtt_subscribe(s_c, "a", 0U, TIMEOUT), -EBUSY);
  pbl_test_assert_eq(pbl_net_mqtt_unsubscribe(s_c, "a", TIMEOUT), -EBUSY);
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), -EBUSY);
  pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), -EBUSY);
}

PBL_TEST(net_mqtt, calls_from_the_callback) {
  prv_connect();
  s_in_callback = prv_reenter;
  prv_rx_publish(0x2U, "t", 1U, "", 0U);

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), 1);
  EXPECT_TX(0x30, 6, 0, 4, 'e', 'c', 'h', 'o');
  EXPECT_TX(0x40, 0x02, 0x00, 0x01);
  prv_expect_no_tx();
}

static void prv_publish_fails(void) {
  s_fs[0].tx_err = -EPIPE;
  s_fs[0].tx_fail_at = s_fs[0].tx_len;
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "echo"}, TIMEOUT), -EPIPE);
  pbl_test_assert_eq(
      pbl_net_mqtt_publish(s_c, &(struct pbl_net_mqtt_message){.topic = "echo"}, TIMEOUT),
      -ENOTCONN);
}

PBL_TEST(net_mqtt, connection_ends_in_the_callback) {
  prv_connect();
  s_in_callback = prv_publish_fails;
  prv_rx_publish(0x2U, "t", 1U, "", 0U);

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), -ENOTCONN);
}

PBL_TEST(net_mqtt, acknowledgement_fails) {
  prv_connect();
  prv_rx_publish(0x2U, "t", 1U, "", 0U);
  s_fs[0].tx_err = -EPIPE;
  s_fs[0].tx_fail_at = s_fs[0].tx_len;

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, TIMEOUT), -EPIPE);
  pbl_test_assert_eq(s_num_msgs, 1);
}

// Keep alive

PBL_TEST(net_mqtt, keep_alive) {
  uint64_t t0;

  s_cfg.keep_alive = 10U;
  prv_connect();
  t0 = s_fake_ticks;
  RX_AT(t0 + 11U * SEC, 0xD0, 0x00);
  s_fs[0].rx_end = -EAGAIN;

  // Pinged once nothing has been sent for the interval, then again
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_SEC(30)), 0);
  EXPECT_TX(0xC0, 0x00);
  EXPECT_TX(0xC0, 0x00);
  prv_expect_no_tx();
  pbl_test_assert_eq(s_fake_ticks, t0 + 30U * SEC);

  // The second ping is not answered within the interval
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_SEC(30)), -ETIMEDOUT);
  pbl_test_assert(!s_fs[0].open);
  pbl_test_assert_eq(s_fake_ticks, t0 + 30U * SEC);
}

PBL_TEST(net_mqtt, keep_alive_early) {
  s_cfg.keep_alive = 10U;
  prv_connect();
  s_fs[0].rx_end = -EAGAIN;

  // Not yet
  s_fake_ticks += 4U * SEC;
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 0);
  prv_expect_no_tx();

  // Past half the interval, as the next call may come too late
  s_fake_ticks += 2U * SEC;
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 0);
  EXPECT_TX(0xC0, 0x00);

  // Not again while it is awaited
  s_fake_ticks += 6U * SEC;
  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), 0);
  prv_expect_no_tx();
}

PBL_TEST(net_mqtt, keep_alive_ping_fails) {
  s_cfg.keep_alive = 10U;
  prv_connect();
  s_fs[0].tx_err = -ENETDOWN;
  s_fs[0].tx_fail_at = s_fs[0].tx_len;
  s_fake_ticks += 10U * SEC;

  pbl_test_assert_eq(pbl_net_mqtt_process(s_c, PBL_NO_WAIT), -ENETDOWN);
  pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), 0);
  s_c = nullptr;
}

PBL_TEST(net_mqtt, disconnect_fails) {
  prv_connect();
  s_fs[0].tx_err = -EPIPE;
  s_fs[0].tx_fail_at = s_fs[0].tx_len;

  pbl_test_assert_eq(pbl_net_mqtt_disconnect(s_c), -EPIPE);
  s_c = nullptr;
  // The client is free again
  fake_sock_reset();
  prv_connect();
}
