/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_sock.h"
#include "tls_test_certs.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <pbl/drivers/rng.h>
#include <pbl/kernel/malloc.h>
#include <pbl/net/tls.h>

#include <mbedtls/platform_time.h>
#include <mbedtls/ssl.h>
#include <mbedtls/threading.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

// The peer of each socket: an mbedTLS session that reads what the code under test sends and
// queues what it answers, run whenever the code under test waits for it

#define TIMEOUT PBL_SEC(10)
#define HOST    "example.com"

// 2027-01-01, within the validity of the test certificates
#define NOW 1798761600

struct prv_peer {
  bool active;
  bool silent;
  bool echo;
  bool done;
  bool got_close;
  int hs_ret;
  size_t rx_pos;
  uint8_t got[8192];
  size_t got_len;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
  mbedtls_x509_crt cert;
  mbedtls_pk_context key;
};

static struct prv_peer s_peer[FAKE_SOCK_MAX];
static time_t s_now;
static uint32_t s_rng;
static bool s_rng_fails;
static int s_rng_reads;
static int s_rng_fail_from;
static size_t s_calloc_max;
// Allocations of the code under test, and the one that fails, 0 for none
static int s_calloc_count;
static int s_calloc_fail_at;
static bool s_in_peer;

static const struct pbl_net_tls_creds s_client_creds = {
  .ca = (const uint8_t *)s_ca_pem,
  .ca_len = sizeof(s_ca_pem),
};

static const struct pbl_net_tls_creds s_server_creds = {
  .cert = (const uint8_t *)s_srv_cert_pem,
  .cert_len = sizeof(s_srv_cert_pem),
  .key = (const uint8_t *)s_srv_key_pem,
  .key_len = sizeof(s_srv_key_pem),
};

time_t pbl_realtime(void) {
  return s_now;
}

void *pbl_calloc(size_t count, size_t size) {
  if (!s_in_peer && s_calloc_max != 0U && count * size > s_calloc_max) {
    return nullptr;
  }
  if (!s_in_peer && ++s_calloc_count == s_calloc_fail_at) {
    return nullptr;
  }

  return calloc(count, size);
}

void pbl_free(void *ptr) {
  free(ptr);
}

const struct pbl_rng *const RNG = nullptr;

static void prv_random(void *buf, size_t len) {
  uint8_t *p = buf;

  for (size_t i = 0U; i < len; i++) {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    p[i] = (uint8_t)s_rng;
  }
}

int pbl_rng_read(const struct pbl_rng *rng, void *buf, size_t len) {
  // The peers draw from it too, through PSA
  if (!s_in_peer && (s_rng_fails || (s_rng_fail_from != 0 && ++s_rng_reads >= s_rng_fail_from))) {
    return -EIO;
  }
  prv_random(buf, len);

  return 0;
}

static int prv_peer_rng(void *ctx, unsigned char *buf, size_t len) {
  prv_random(buf, len);

  return 0;
}

static int prv_peer_send(void *ctx, const unsigned char *buf, size_t len) {
  fake_sock_rx((int)(intptr_t)ctx, buf, len);

  return (int)len;
}

static int prv_peer_recv(void *ctx, unsigned char *buf, size_t len) {
  int s = (int)(intptr_t)ctx;
  struct prv_peer *p = &s_peer[s];
  size_t n = PBL_MIN(len, s_fs[s].tx_len - p->rx_pos);

  if (n == 0U) {
    return MBEDTLS_ERR_SSL_WANT_READ;
  }
  memcpy(buf, &s_fs[s].tx[p->rx_pos], n);
  p->rx_pos += n;

  return (int)n;
}

// Runs the peer of @p s on what it has been sent
static void prv_pump(int s) {
  struct prv_peer *p = &s_peer[s];

  if (!p->active || p->silent) {
    return;
  }

  s_in_peer = true;
  if (!p->done) {
    p->hs_ret = mbedtls_ssl_handshake(&p->ssl);
    p->done = p->hs_ret == 0;
  }

  while (p->done) {
    int ret = mbedtls_ssl_read(&p->ssl, &p->got[p->got_len], sizeof(p->got) - p->got_len);

    if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
      p->got_close = true;
    }
    if (ret <= 0) {
      break;
    }
    if (p->echo) {
      pbl_test_assert_eq(mbedtls_ssl_write(&p->ssl, &p->got[p->got_len], (size_t)ret), ret);
    }
    p->got_len += (size_t)ret;
  }
  s_in_peer = false;
}

static void prv_peer_init(int s, int endpoint, int max_version) {
  struct prv_peer *p = &s_peer[s];

  memset(p, 0, sizeof(*p));
  p->active = true;
  mbedtls_ssl_init(&p->ssl);
  mbedtls_ssl_config_init(&p->conf);
  mbedtls_x509_crt_init(&p->ca);
  mbedtls_x509_crt_init(&p->cert);
  mbedtls_pk_init(&p->key);

  pbl_test_assert_eq(mbedtls_ssl_config_defaults(&p->conf, endpoint, MBEDTLS_SSL_TRANSPORT_STREAM,
                                                 MBEDTLS_SSL_PRESET_DEFAULT),
                     0);
  mbedtls_ssl_conf_rng(&p->conf, prv_peer_rng, nullptr);
  mbedtls_ssl_conf_max_tls_version(&p->conf, max_version);
}

static void prv_peer_setup(int s) {
  struct prv_peer *p = &s_peer[s];

  pbl_test_assert_eq(mbedtls_ssl_setup(&p->ssl, &p->conf), 0);
  mbedtls_ssl_set_bio(&p->ssl, (void *)(intptr_t)s, prv_peer_send, prv_peer_recv, nullptr);
}

// A server presenting @p cert for example.com
static void prv_peer_server(int s, int max_version) {
  struct prv_peer *p = &s_peer[s];

  prv_peer_init(s, MBEDTLS_SSL_IS_SERVER, max_version);
  pbl_test_assert_eq(
      mbedtls_x509_crt_parse(&p->cert, (const uint8_t *)s_srv_cert_pem, sizeof(s_srv_cert_pem)), 0);
  pbl_test_assert_eq(
      mbedtls_pk_parse_key(&p->key, (const uint8_t *)s_srv_key_pem, sizeof(s_srv_key_pem), nullptr,
                           0U, prv_peer_rng, nullptr),
      0);
  pbl_test_assert_eq(mbedtls_ssl_conf_own_cert(&p->conf, &p->cert, &p->key), 0);
  mbedtls_ssl_conf_authmode(&p->conf, MBEDTLS_SSL_VERIFY_NONE);
  prv_peer_setup(s);
}

// A client checking the server against the test CA
static void prv_peer_client(int s, int max_version) {
  struct prv_peer *p = &s_peer[s];

  prv_peer_init(s, MBEDTLS_SSL_IS_CLIENT, max_version);
  pbl_test_assert_eq(mbedtls_x509_crt_parse(&p->ca, (const uint8_t *)s_ca_pem, sizeof(s_ca_pem)),
                     0);
  mbedtls_ssl_conf_ca_chain(&p->conf, &p->ca, nullptr);
  mbedtls_ssl_conf_authmode(&p->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
  prv_peer_setup(s);
  pbl_test_assert_eq(mbedtls_ssl_set_hostname(&p->ssl, HOST), 0);
}

static void prv_peer_free(int s) {
  struct prv_peer *p = &s_peer[s];

  if (!p->active) {
    return;
  }
  mbedtls_ssl_free(&p->ssl);
  mbedtls_ssl_config_free(&p->conf);
  mbedtls_x509_crt_free(&p->ca);
  mbedtls_x509_crt_free(&p->cert);
  mbedtls_pk_free(&p->key);
  p->active = false;
}

// A socket, connected, with nothing sent or received yet
static int prv_socket(void) {
  int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);

  pbl_test_assert(s >= 0);
  s_fs[s] = (struct fake_sock){.open = true, .family = PBL_NET_IPV4, .rx_end = -EAGAIN};

  return s;
}

static void prv_mutex_init(mbedtls_threading_mutex_t *m) {
}

static void prv_mutex_free(mbedtls_threading_mutex_t *m) {
}

static int prv_mutex_lock(mbedtls_threading_mutex_t *m) {
  return 0;
}

static int prv_mutex_unlock(mbedtls_threading_mutex_t *m) {
  return 0;
}

PBL_TEST_SETUP(net_tls) {
  static bool psa_ready;

  fake_sock_reset();
  s_fake_on_empty = prv_pump;
  s_now = NOW;
  s_rng = 0x12345678U;
  s_rng_fails = false;
  s_rng_reads = 0;
  s_rng_fail_from = 0;
  s_calloc_max = 0U;
  s_calloc_count = 0;
  s_calloc_fail_at = 0;
  s_in_peer = false;
  memset(s_peer, 0, sizeof(s_peer));

  // The peers need PSA before the code under test has set it up
  if (!psa_ready) {
    mbedtls_threading_set_alt(prv_mutex_init, prv_mutex_free, prv_mutex_lock, prv_mutex_unlock);
    pbl_test_assert_eq(psa_crypto_init(), PSA_SUCCESS);
    psa_ready = true;
  }
}

PBL_TEST_TEARDOWN(net_tls) {
  for (int s = 0; s < FAKE_SOCK_MAX; s++) {
    if (s_fs[s].open) {
      (void)pbl_net_tls_close(s);
    }
    prv_peer_free(s);
  }
}

static void prv_round_trip(int s) {
  char buf[32];

  s_peer[s].echo = true;
  pbl_test_assert_eq(pbl_net_tls_send(s, "hello", 5U, TIMEOUT), 5);
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, sizeof(buf), TIMEOUT), 5);
  pbl_test_assert_mem_eq(buf, "hello", 5);
  pbl_test_assert_eq(s_peer[s].got_len, 5U);
}

PBL_TEST(net_tls, connect_tls13) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);
  prv_round_trip(s);
  pbl_test_assert(s_peer[s].done);
  pbl_test_assert_eq(mbedtls_ssl_get_version_number(&s_peer[s].ssl), MBEDTLS_SSL_VERSION_TLS1_3);

  // The peer is told the session closes
  pbl_test_assert_eq(pbl_net_tls_close(s), 0);
  pbl_test_assert(!s_fs[s].open);
  prv_pump(s);
  pbl_test_assert(s_peer[s].got_close);
}

PBL_TEST(net_tls, connect_tls12) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_2);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, PBL_FOREVER), 0);
  pbl_test_assert_eq(mbedtls_ssl_get_version_number(&s_peer[s].ssl), MBEDTLS_SSL_VERSION_TLS1_2);
  prv_round_trip(s);
}

PBL_TEST(net_tls, accept) {
  int s = prv_socket();
  char buf[16];

  prv_peer_client(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_accept(s, &s_server_creds, TIMEOUT), 0);

  // The client's first data, sent with its last flight
  pbl_test_assert_eq(mbedtls_ssl_write(&s_peer[s].ssl, (const uint8_t *)"ping", 4U), 4);
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, sizeof(buf), TIMEOUT), 4);
  pbl_test_assert_mem_eq(buf, "ping", 4);
  pbl_test_assert_eq(pbl_net_tls_send(s, "pong", 4U, TIMEOUT), 4);
  prv_pump(s);
  pbl_test_assert_eq(s_peer[s].got_len, 4U);
  pbl_test_assert_mem_eq(s_peer[s].got, "pong", 4);
}

PBL_TEST(net_tls, accept_tls12) {
  int s = prv_socket();

  prv_peer_client(s, MBEDTLS_SSL_VERSION_TLS1_2);
  pbl_test_assert_eq(pbl_net_tls_accept(s, &s_server_creds, TIMEOUT), 0);
  // The client checked the chain
  prv_pump(s);
  pbl_test_assert_eq(s_peer[s].hs_ret, 0);
  pbl_test_assert(s_peer[s].done);
}

PBL_TEST(net_tls, client_certificate_given) {
  struct pbl_net_tls_creds creds = s_server_creds;
  int s = prv_socket();

  creds.ca = s_client_creds.ca;
  creds.ca_len = s_client_creds.ca_len;
  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &creds, TIMEOUT), 0);
}

PBL_TEST(net_tls, bad_arguments) {
  const struct pbl_net_tls_creds no_ca = {0};
  const struct pbl_net_tls_creds no_key = {
    .ca = s_client_creds.ca,
    .ca_len = s_client_creds.ca_len,
    .cert = s_server_creds.cert,
    .cert_len = s_server_creds.cert_len,
  };
  const struct pbl_net_tls_creds cert_only = {
    .cert = s_server_creds.cert,
    .cert_len = s_server_creds.cert_len
  };
  int s = prv_socket();

  pbl_test_assert_eq(pbl_net_tls_connect(s, nullptr, &s_client_creds, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, nullptr, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &no_ca, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &no_key, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_tls_accept(s, nullptr, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_tls_accept(s, &no_ca, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_tls_accept(s, &cert_only, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(s_fs[s].tx_len, 0U);

  // Without a session
  pbl_test_assert_eq(pbl_net_tls_send(s, "x", 1U, TIMEOUT), -EBADF);
  pbl_test_assert_eq(pbl_net_tls_recv(s, (char[1]){0}, 1U, TIMEOUT), -EBADF);
  pbl_test_assert_eq(pbl_net_tls_close(s), 0);
  pbl_test_assert(!s_fs[s].open);
}

PBL_TEST(net_tls, unreadable_credentials) {
  static const uint8_t junk[] =
      "-----BEGIN CERTIFICATE-----\nnot base64!\n-----END CERTIFICATE-----\n";
  const struct pbl_net_tls_creds bad_ca = {.ca = junk, .ca_len = sizeof(junk)};
  const struct pbl_net_tls_creds bad_cert = {
    .cert = junk,
    .cert_len = sizeof(junk),
    .key = s_server_creds.key,
    .key_len = s_server_creds.key_len
  };
  const struct pbl_net_tls_creds bad_key = {
    .cert = s_server_creds.cert,
    .cert_len = s_server_creds.cert_len,
    .key = junk,
    .key_len = sizeof(junk)
  };
  int s = prv_socket();

  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &bad_ca, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_tls_accept(s, &bad_cert, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(pbl_net_tls_accept(s, &bad_key, TIMEOUT), -EINVAL);
  pbl_test_assert_eq(s_fs[s].tx_len, 0U);
  // Nothing was left behind for the socket
  pbl_test_assert_eq(pbl_net_tls_send(s, "x", 1U, TIMEOUT), -EBADF);
}

PBL_TEST(net_tls, certificate_checks) {
  const struct pbl_net_tls_creds other_ca = {
    .ca = (const uint8_t *)s_other_ca_pem,
    .ca_len = sizeof(s_other_ca_pem)
  };
  int s;

  // Another CA
  s = prv_socket();
  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &other_ca, TIMEOUT), -EACCES);
  pbl_test_assert(s_fs[s].open);
  pbl_test_assert_eq(pbl_net_tls_close(s), 0);
  prv_peer_free(s);

  // Another name
  s = prv_socket();
  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_2);
  pbl_test_assert_eq(pbl_net_tls_connect(s, "example.org", &s_client_creds, TIMEOUT), -EACCES);
  pbl_test_assert_eq(pbl_net_tls_close(s), 0);
  prv_peer_free(s);

  // Expired, and not valid yet, by the wall clock
  s = prv_socket();
  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  s_now = 2095891200;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -EACCES);
  pbl_test_assert_eq(pbl_net_tls_close(s), 0);
  prv_peer_free(s);

  s = prv_socket();
  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  s_now = 1748736000;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -EACCES);
}

PBL_TEST(net_tls, one_session_per_socket) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -EBUSY);
  pbl_test_assert_eq(pbl_net_tls_accept(s, &s_server_creds, TIMEOUT), -EBUSY);
  // The session is still there
  prv_round_trip(s);
}

PBL_TEST(net_tls, sessions_run_out) {
  int s[CONFIG_NET_TLS_SESSIONS + 1];

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s); i++) {
    s[i] = prv_socket();
    prv_peer_server(s[i], MBEDTLS_SSL_VERSION_TLS1_3);
  }
  for (size_t i = 0U; i < CONFIG_NET_TLS_SESSIONS; i++) {
    pbl_test_assert_eq(pbl_net_tls_connect(s[i], HOST, &s_client_creds, TIMEOUT), 0);
  }
  pbl_test_assert_eq(
      pbl_net_tls_connect(s[CONFIG_NET_TLS_SESSIONS], HOST, &s_client_creds, TIMEOUT), -ENFILE);

  // One ending makes room
  pbl_test_assert_eq(pbl_net_tls_close(s[0]), 0);
  pbl_test_assert_eq(
      pbl_net_tls_connect(s[CONFIG_NET_TLS_SESSIONS], HOST, &s_client_creds, TIMEOUT), 0);
  prv_round_trip(s[CONFIG_NET_TLS_SESSIONS]);
  prv_round_trip(s[1]);
}

PBL_TEST(net_tls, out_of_memory) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);

  // No room for the session, then none for its buffers
  s_calloc_max = 1U;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -ENOMEM);
  s_calloc_max = CONFIG_NET_TLS_OUT_LEN;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -ENOMEM);
  pbl_test_assert_eq(s_fs[s].tx_len, 0U);

  s_calloc_max = 0U;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);
}

// Starts a session, counting the allocations of the code under test from 0
static int prv_start(int s, bool server) {
  s_in_peer = true;
  if (server) {
    prv_peer_client(s, MBEDTLS_SSL_VERSION_TLS1_3);
  } else {
    prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  }
  s_in_peer = false;
  s_calloc_count = 0;

  return server ? pbl_net_tls_accept(s, &s_server_creds, TIMEOUT)
                : pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT);
}

// Fails each of the allocations of setting up and starting a session in turn, then all of a
// handshake a few at a time
static void prv_out_of_memory_anywhere(bool server) {
  int total;
  int s;

  s = prv_socket();
  pbl_test_assert_eq(prv_start(s, server), 0);
  total = s_calloc_count;
  pbl_test_assert_eq(pbl_net_tls_close(s), 0);
  prv_peer_free(s);

  for (int n = 1; n <= total; n += n < 32 ? 1 : total / 32) {
    int ret;

    s = prv_socket();
    s_calloc_fail_at = n;
    ret = prv_start(s, server);
    s_calloc_fail_at = 0;
    // mbedTLS reports a key it ran out of heap reading as one of no known format, and a chain it
    // ran out of heap checking as one that does not check out
    pbl_test_assert_msg(
        ret == -ENOMEM || ret == -ECONNABORTED || ret == -EACCES || (server && ret == -EINVAL),
        "%d at %d", ret, n);
    pbl_test_assert_eq(pbl_net_tls_close(s), 0);
    prv_peer_free(s);
  }

  s = prv_socket();
  pbl_test_assert_eq(prv_start(s, server), 0);
  if (!server) {
    prv_round_trip(s);
  }
}

PBL_TEST(net_tls, out_of_memory_anywhere_connecting) {
  prv_out_of_memory_anywhere(false);
}

PBL_TEST(net_tls, out_of_memory_anywhere_accepting) {
  prv_out_of_memory_anywhere(true);
}

PBL_TEST(net_tls, handshake_timeout) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  s_peer[s].silent = true;

  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -ETIMEDOUT);
  pbl_test_assert_eq(s_fake_ticks, 1000U + TIMEOUT.ticks);
  // The ClientHello went
  pbl_test_assert_gt(s_fs[s].tx_len, 0U);
  pbl_test_assert(s_fs[s].open);
}

PBL_TEST(net_tls, handshake_stream_ends) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  s_peer[s].silent = true;
  s_fs[s].rx_end = 0;

  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -ECONNRESET);
}

PBL_TEST(net_tls, handshake_socket_errors) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  s_peer[s].silent = true;
  s_fs[s].rx_end = -ENETDOWN;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -ENETDOWN);

  s_fs[s].tx_err = -EPIPE;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -EPIPE);

  s_fs[s].tx_err = -EAGAIN;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -ETIMEDOUT);
}

PBL_TEST(net_tls, handshake_garbage) {
  int s = prv_socket();

  fake_sock_rx_str(s, "HTTP/1.1 400 Bad Request\r\n\r\n");
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -ECONNABORTED);
}

PBL_TEST(net_tls, no_randomness) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  s_rng_fails = true;
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), -ECONNABORTED);
}

PBL_TEST(net_tls, randomness_runs_out_later) {
  int ret = -ECONNABORTED;

  // The RNG failing from each of its reads on, until the handshake needs no more
  for (int n = 1; ret != 0; n++) {
    int s = prv_socket();

    prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
    s_rng_reads = 0;
    s_rng_fail_from = n;
    ret = pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT);
    s_rng_fail_from = 0;
    pbl_test_assert_msg(ret == 0 || ret == -ECONNABORTED, "%d at %d", ret, n);
    pbl_test_assert_eq(pbl_net_tls_close(s), 0);
    prv_peer_free(s);
    pbl_test_assert_lt(n, 100);
  }
}

PBL_TEST(net_tls, time_sources) {
  long long t = 0;

  s_fake_ticks = 3U * PBL_TICK_HZ;
  pbl_test_assert_eq(mbedtls_ms_time(), 3000);
  pbl_test_assert_eq(pbl_net__tls_time(&t), NOW);
  pbl_test_assert_eq(t, NOW);
}

PBL_TEST(net_tls, send_in_records) {
  static uint8_t data[CONFIG_NET_TLS_OUT_LEN + 1000U];
  size_t sent = 0U;
  int s = prv_socket();

  for (size_t i = 0U; i < sizeof(data); i++) {
    data[i] = (uint8_t)(i * 7U);
  }
  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);

  // At most a record at a time
  while (sent < sizeof(data)) {
    int ret = pbl_net_tls_send(s, &data[sent], sizeof(data) - sent, TIMEOUT);

    pbl_test_assert_gt(ret, 0);
    pbl_test_assert_le(ret, CONFIG_NET_TLS_OUT_LEN);
    sent += (size_t)ret;
  }
  prv_pump(s);
  pbl_test_assert_eq(s_peer[s].got_len, sizeof(data));
  pbl_test_assert_mem_eq(s_peer[s].got, data, sizeof(data));
}

PBL_TEST(net_tls, send_errors) {
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);

  // No room in time: the same data is to be sent again
  s_fs[s].tx_err = -EAGAIN;
  s_fs[s].tx_fail_at = s_fs[s].tx_len;
  pbl_test_assert_eq(pbl_net_tls_send(s, "abc", 3U, PBL_SEC(1)), -EAGAIN);
  s_fs[s].tx_err = 0;
  pbl_test_assert_eq(pbl_net_tls_send(s, "abc", 3U, PBL_SEC(1)), 3);
  prv_pump(s);
  pbl_test_assert_eq(s_peer[s].got_len, 3U);

  s_fs[s].tx_err = -ECONNRESET;
  s_fs[s].tx_fail_at = s_fs[s].tx_len;
  pbl_test_assert_eq(pbl_net_tls_send(s, "abc", 3U, PBL_SEC(1)), -ECONNRESET);

  // No closing alert after the socket failed
  pbl_test_assert_eq(pbl_net_tls_close(s), 0);
  prv_pump(s);
  pbl_test_assert(!s_peer[s].got_close);
}

PBL_TEST(net_tls, recv_errors) {
  char buf[16];
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);

  // Nothing in time
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, sizeof(buf), PBL_SEC(1)), -EAGAIN);

  // A record that does not check out
  pbl_test_assert_eq(mbedtls_ssl_write(&s_peer[s].ssl, (const uint8_t *)"data", 4U), 4);
  s_fs[s].rx[s_fs[s].rx_len - 1U] ^= 0x01U;
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, sizeof(buf), PBL_SEC(1)), -ECONNABORTED);
}

PBL_TEST(net_tls, recv_socket_error) {
  char buf[16];
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);
  prv_pump(s);

  s_fs[s].rx_end = -EHOSTUNREACH;
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, sizeof(buf), PBL_SEC(1)), -EHOSTUNREACH);
}

PBL_TEST(net_tls, peer_closes) {
  char buf[16];
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);
  prv_pump(s);

  pbl_test_assert_eq(mbedtls_ssl_write(&s_peer[s].ssl, (const uint8_t *)"last", 4U), 4);
  pbl_test_assert_eq(mbedtls_ssl_close_notify(&s_peer[s].ssl), 0);
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, sizeof(buf), TIMEOUT), 4);
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, sizeof(buf), TIMEOUT), 0);
}

PBL_TEST(net_tls, stream_ends_without_closing) {
  char buf[16];
  int s = prv_socket();

  prv_peer_server(s, MBEDTLS_SSL_VERSION_TLS1_3);
  pbl_test_assert_eq(pbl_net_tls_connect(s, HOST, &s_client_creds, TIMEOUT), 0);
  prv_pump(s);
  s_fs[s].rx_end = 0;

  // What came may be cut short
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, sizeof(buf), TIMEOUT), -ECONNRESET);
  pbl_test_assert_eq(pbl_net_tls_recv(s, buf, 0U, TIMEOUT), 0);
}
