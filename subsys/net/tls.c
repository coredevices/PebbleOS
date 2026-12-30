/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>
#include <time.h>

#include <pbl/drivers/rng.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/net/socket.h>
#include <pbl/net/tls.h>
#include <pbl/util/size.h>
#include <pbl/util/time.h>

#include <mbedtls/asn1.h>
#include <mbedtls/bignum.h>
#include <mbedtls/cipher.h>
#include <mbedtls/ecp.h>
#include <mbedtls/error.h>
#include <mbedtls/md.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/pem.h>
#include <mbedtls/pk.h>
#include <mbedtls/platform_time.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/ssl.h>
#include <mbedtls/threading.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

// How long the peer is given to take the closing alert
#define CLOSE_NOTIFY_MS 1000U

struct prv_session {
  int s;
  // Held by the table, until the session is closed, and by each call using it
  uint8_t refs;
  // Out of the table
  bool dead;
  // Serialises the calls using the session
  struct pbl_mutex lock;
  bool established;
  // Until when the socket may be waited on, in ticks: UINT64_MAX for no limit
  uint64_t deadline;
  // What the socket failed with, if it did
  int sock_err;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
  mbedtls_x509_crt cert;
  mbedtls_pk_context key;
};

static PBL_MUTEX_DEFINE(s_lock);
static bool s_ready;
static struct prv_session *s_sessions[CONFIG_NET_TLS_SESSIONS];

long long pbl_net__tls_time(long long *t) {
  long long now = (long long)pbl_realtime();

  if (t != nullptr) {
    *t = now;
  }

  return now;
}

mbedtls_ms_time_t mbedtls_ms_time(void) {
  return (mbedtls_ms_time_t)pbl_uptime_ms();
}

struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *tt, struct tm *tm_buf) {
  const time_t t = (time_t)*tt;
  struct pbl_tm tm;

  (void)pbl_gmtime_r(&t, &tm);
  *tm_buf = (struct tm){
    .tm_sec = tm.tm_sec,
    .tm_min = tm.tm_min,
    .tm_hour = tm.tm_hour,
    .tm_mday = tm.tm_mday,
    .tm_mon = tm.tm_mon,
    .tm_year = tm.tm_year,
    .tm_wday = tm.tm_wday,
    .tm_yday = tm.tm_yday,
  };

  return tm_buf;
}

psa_status_t mbedtls_psa_external_get_random(mbedtls_psa_external_random_context_t *context,
                                             uint8_t *output, size_t output_size,
                                             size_t *output_length) {
  if (pbl_rng_read(RNG, output, output_size) != 0) {
    return PSA_ERROR_INSUFFICIENT_ENTROPY;
  }

  *output_length = output_size;

  return PSA_SUCCESS;
}

static int prv_rng(void *ctx, unsigned char *buf, size_t len) {
  return pbl_rng_read(RNG, buf, len) == 0 ? 0 : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static void prv_mutex_init(mbedtls_threading_mutex_t *m) {
  pbl_mutex_init(&m->m);
}

static void prv_mutex_free(mbedtls_threading_mutex_t *m) {
  pbl_mutex_deinit(&m->m);
}

static int prv_mutex_lock(mbedtls_threading_mutex_t *m) {
  return pbl_mutex_lock(&m->m, PBL_FOREVER) == 0 ? 0 : MBEDTLS_ERR_THREADING_MUTEX_ERROR;
}

static int prv_mutex_unlock(mbedtls_threading_mutex_t *m) {
  pbl_mutex_unlock(&m->m);
  return 0;
}

// Called with s_lock held
static int prv_init(void) {
  if (s_ready) {
    return 0;
  }

  mbedtls_threading_set_alt(prv_mutex_init, prv_mutex_free, prv_mutex_lock, prv_mutex_unlock);
  if (psa_crypto_init() != PSA_SUCCESS) {
    mbedtls_threading_free_alt();
    return -EIO;
  }
  s_ready = true;

  return 0;
}

static void prv_deadline(struct prv_session *ss, pbl_timeout_t timeout) {
  ss->deadline = pbl_timeout_is_forever(timeout) ? UINT64_MAX : pbl_uptime_ticks() + timeout.ticks;
}

// What is left until the deadline, or a timeout of zero once it has passed
static pbl_timeout_t prv_left(const struct prv_session *ss) {
  uint64_t now;

  if (ss->deadline == UINT64_MAX) {
    return PBL_FOREVER;
  }

  now = pbl_uptime_ticks();

  return PBL_TICKS(now < ss->deadline ? (pbl_tick_t)(ss->deadline - now) : 0U);
}

static bool prv_expired(const struct prv_session *ss) {
  return ss->deadline != UINT64_MAX && pbl_uptime_ticks() >= ss->deadline;
}

static int prv_bio_send(void *ctx, const unsigned char *buf, size_t len) {
  struct prv_session *ss = ctx;
  pbl_timeout_t left = prv_left(ss);
  int ret;

  ret = pbl_net_send(ss->s, buf, len, left);
  if (ret == -EAGAIN) {
    return MBEDTLS_ERR_SSL_WANT_WRITE;
  }
  if (ret < 0) {
    ss->sock_err = ret;
    return MBEDTLS_ERR_NET_SEND_FAILED;
  }

  return ret;
}

static int prv_bio_recv(void *ctx, unsigned char *buf, size_t len) {
  struct prv_session *ss = ctx;
  pbl_timeout_t left = prv_left(ss);
  int ret;

  ret = pbl_net_recv(ss->s, buf, len, left);
  if (ret == -EAGAIN) {
    return MBEDTLS_ERR_SSL_WANT_READ;
  }
  if (ret < 0) {
    ss->sock_err = ret;
    return MBEDTLS_ERR_NET_RECV_FAILED;
  }

  return ret;
}

// Whether an error of mbedTLS, the sum of a high-level one and a low-level one, is of the heap
// running out
static bool prv_alloc_failed(int ret) {
  int high = -(-ret & 0xFF80);
  int low = -(-ret & 0x7F);

  switch (high) {
    case MBEDTLS_ERR_SSL_ALLOC_FAILED:
    case MBEDTLS_ERR_X509_ALLOC_FAILED:
    case MBEDTLS_ERR_PK_ALLOC_FAILED:
    case MBEDTLS_ERR_PEM_ALLOC_FAILED:
    case MBEDTLS_ERR_ECP_ALLOC_FAILED:
    case MBEDTLS_ERR_MD_ALLOC_FAILED:
    case MBEDTLS_ERR_CIPHER_ALLOC_FAILED:
      return true;
    default:
      return low == MBEDTLS_ERR_MPI_ALLOC_FAILED || low == MBEDTLS_ERR_ASN1_ALLOC_FAILED;
  }
}

// An error of setting a session up as an errno: the heap running out, or what it was given
// unusable
static int prv_setup_err(int ret) {
  return prv_alloc_failed(ret) ? -ENOMEM : -EINVAL;
}

// An error of mbedTLS as an errno
static int prv_err(const struct prv_session *ss, int ret) {
  if (ss->sock_err != 0) {
    return ss->sock_err;
  }
  if (prv_alloc_failed(ret)) {
    return -ENOMEM;
  }

  switch (ret) {
    case MBEDTLS_ERR_SSL_WANT_READ:
    case MBEDTLS_ERR_SSL_WANT_WRITE:
      return -ETIMEDOUT;
    case MBEDTLS_ERR_X509_CERT_VERIFY_FAILED:
      return -EACCES;
    case MBEDTLS_ERR_SSL_CONN_EOF:
      return -ECONNRESET;
    default:
      return -ECONNABORTED;
  }
}

static struct prv_session *prv_find(int s) {
  struct prv_session *ss = nullptr;

  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_sessions); i++) {
    if (s_sessions[i] != nullptr && s_sessions[i]->s == s) {
      ss = s_sessions[i];
      ss->refs++;
      break;
    }
  }
  pbl_mutex_unlock(&s_lock);

  return ss;
}

static void prv_free(struct prv_session *ss) {
  mbedtls_ssl_free(&ss->ssl);
  mbedtls_ssl_config_free(&ss->conf);
  mbedtls_x509_crt_free(&ss->ca);
  mbedtls_x509_crt_free(&ss->cert);
  mbedtls_pk_free(&ss->key);
  pbl_mutex_deinit(&ss->lock);
  pbl_free(ss);
}

static void prv_put(struct prv_session *ss) {
  bool last;

  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);
  last = --ss->refs == 0U;
  pbl_mutex_unlock(&s_lock);

  if (last) {
    prv_free(ss);
  }
}

// Takes the session out of the table: returns false if it already was
static bool prv_remove(struct prv_session *ss) {
  bool removed = false;

  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_sessions); i++) {
    if (s_sessions[i] == ss) {
      s_sessions[i] = nullptr;
      ss->dead = true;
      removed = true;
    }
  }
  pbl_mutex_unlock(&s_lock);

  if (removed) {
    prv_put(ss);
  }

  return removed;
}

// The session on @p s, locked for the caller until prv_release()
static struct prv_session *prv_acquire(int s) {
  struct prv_session *ss = prv_find(s);
  bool dead;

  if (ss == nullptr) {
    return nullptr;
  }

  (void)pbl_mutex_lock(&ss->lock, PBL_FOREVER);

  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);
  dead = ss->dead;
  pbl_mutex_unlock(&s_lock);

  if (dead) {
    pbl_mutex_unlock(&ss->lock);
    prv_put(ss);
    return nullptr;
  }

  return ss;
}

static void prv_release(struct prv_session *ss) {
  pbl_mutex_unlock(&ss->lock);
  prv_put(ss);
}

// A session on @p s, in the table, locked for the caller until prv_release()
static int prv_new(int s, struct prv_session **out) {
  struct prv_session *ss;
  size_t slot = PBL_ARRAY_SIZE(s_sessions);
  int ret;

  (void)pbl_mutex_lock(&s_lock, PBL_FOREVER);

  ret = prv_init();
  for (size_t i = 0U; ret == 0 && i < PBL_ARRAY_SIZE(s_sessions); i++) {
    if (s_sessions[i] == nullptr) {
      slot = PBL_MIN(slot, i);
    } else if (s_sessions[i]->s == s) {
      ret = -EBUSY;
    }
  }
  if (ret == 0 && slot == PBL_ARRAY_SIZE(s_sessions)) {
    ret = -ENFILE;
  }

  ss = ret == 0 ? pbl_calloc(1U, sizeof(*ss)) : nullptr;
  if (ret == 0 && ss == nullptr) {
    ret = -ENOMEM;
  }

  if (ret == 0) {
    ss->s = s;
    // The table's and the caller's
    ss->refs = 2U;
    pbl_mutex_init(&ss->lock);
    (void)pbl_mutex_lock(&ss->lock, PBL_FOREVER);
    mbedtls_ssl_init(&ss->ssl);
    mbedtls_ssl_config_init(&ss->conf);
    mbedtls_x509_crt_init(&ss->ca);
    mbedtls_x509_crt_init(&ss->cert);
    mbedtls_pk_init(&ss->key);
    s_sessions[slot] = ss;
    *out = ss;
  }

  pbl_mutex_unlock(&s_lock);

  return ret;
}

static int prv_parse_creds(struct prv_session *ss, const struct pbl_net_tls_creds *creds) {
  int ret;

  if (creds->ca != nullptr) {
    ret = mbedtls_x509_crt_parse(&ss->ca, creds->ca, creds->ca_len);
    if (ret != 0) {
      return prv_setup_err(ret);
    }
    mbedtls_ssl_conf_ca_chain(&ss->conf, &ss->ca, nullptr);
  }

  if (creds->cert != nullptr) {
    ret = mbedtls_x509_crt_parse(&ss->cert, creds->cert, creds->cert_len);
    if (ret == 0) {
      ret =
          mbedtls_pk_parse_key(&ss->key, creds->key, creds->key_len, nullptr, 0U, prv_rng, nullptr);
    }
    if (ret == 0) {
      ret = mbedtls_ssl_conf_own_cert(&ss->conf, &ss->cert, &ss->key);
    }
    if (ret != 0) {
      return prv_setup_err(ret);
    }
  }

  return 0;
}

static int prv_handshake(int s, int endpoint, const char *host,
                         const struct pbl_net_tls_creds *creds, pbl_timeout_t timeout) {
  struct prv_session *ss = nullptr;
  int ret;

  ret = prv_new(s, &ss);
  if (ret != 0) {
    return ret;
  }

  prv_deadline(ss, timeout);

  ret = mbedtls_ssl_config_defaults(&ss->conf, endpoint, MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT);
  if (ret != 0) {
    ret = -ENOMEM;
    goto fail;
  }

  mbedtls_ssl_conf_rng(&ss->conf, prv_rng, nullptr);
  mbedtls_ssl_conf_min_tls_version(&ss->conf, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_authmode(&ss->conf, endpoint == MBEDTLS_SSL_IS_CLIENT
                                           ? MBEDTLS_SSL_VERIFY_REQUIRED
                                           : MBEDTLS_SSL_VERIFY_NONE);

  ret = prv_parse_creds(ss, creds);
  if (ret != 0) {
    goto fail;
  }

  ret = mbedtls_ssl_setup(&ss->ssl, &ss->conf);
  if (ret == 0 && host != nullptr) {
    ret = mbedtls_ssl_set_hostname(&ss->ssl, host);
  }
  if (ret != 0) {
    ret = prv_setup_err(ret);
    goto fail;
  }

  mbedtls_ssl_set_bio(&ss->ssl, ss, prv_bio_send, prv_bio_recv, nullptr);

  do {
    ret = mbedtls_ssl_handshake(&ss->ssl);
  } while ((ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) &&
           !prv_expired(ss));

  if (ret != 0) {
    ret = prv_err(ss, ret);
    goto fail;
  }

  ss->established = true;
  prv_release(ss);

  return 0;

fail:
  (void)prv_remove(ss);
  prv_release(ss);
  return ret;
}

int pbl_net_tls_connect(int s, const char *host, const struct pbl_net_tls_creds *creds,
                        pbl_timeout_t timeout) {
  if (host == nullptr || creds == nullptr || creds->ca == nullptr ||
      (creds->cert != nullptr && creds->key == nullptr)) {
    return -EINVAL;
  }

  return prv_handshake(s, MBEDTLS_SSL_IS_CLIENT, host, creds, timeout);
}

int pbl_net_tls_accept(int s, const struct pbl_net_tls_creds *creds, pbl_timeout_t timeout) {
  if (creds == nullptr || creds->cert == nullptr || creds->key == nullptr) {
    return -EINVAL;
  }

  return prv_handshake(s, MBEDTLS_SSL_IS_SERVER, nullptr, creds, timeout);
}

int pbl_net_tls_send(int s, const void *data, size_t len, pbl_timeout_t timeout) {
  struct prv_session *ss = prv_acquire(s);
  int ret;

  if (ss == nullptr) {
    return -EBADF;
  }

  prv_deadline(ss, timeout);

  do {
    ret = mbedtls_ssl_write(&ss->ssl, data, len);
  } while ((ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) &&
           !prv_expired(ss));

  if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
    ret = -EAGAIN;
  } else if (ret < 0) {
    ret = prv_err(ss, ret);
  }

  prv_release(ss);

  return ret;
}

int pbl_net_tls_recv(int s, void *buf, size_t len, pbl_timeout_t timeout) {
  struct prv_session *ss = prv_acquire(s);
  int ret;

  if (ss == nullptr) {
    return -EBADF;
  }

  prv_deadline(ss, timeout);

  do {
    ret = mbedtls_ssl_read(&ss->ssl, buf, len);
  } while ((ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) &&
           !prv_expired(ss));

  switch (ret) {
    case MBEDTLS_ERR_SSL_WANT_READ:
    case MBEDTLS_ERR_SSL_WANT_WRITE:
      ret = -EAGAIN;
      break;
    case MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY:
      ret = 0;
      break;
    case 0:
      // The stream ended without close_notify: what came may be cut short
      ret = len > 0U ? -ECONNRESET : 0;
      break;
    default:
      ret = ret < 0 ? prv_err(ss, ret) : ret;
      break;
  }

  prv_release(ss);

  return ret;
}

int pbl_net_tls_close(int s) {
  struct prv_session *ss = prv_find(s);
  int ret;

  if (ss == nullptr) {
    return pbl_net_close(s);
  }

  if (!prv_remove(ss)) {
    prv_put(ss);
    return -EBADF;
  }

  // A call in progress is not waited for: closing the socket ends it
  if (pbl_mutex_lock(&ss->lock, PBL_NO_WAIT) == 0) {
    if (ss->established && ss->sock_err == 0) {
      prv_deadline(ss, PBL_MSEC(CLOSE_NOTIFY_MS));
      (void)mbedtls_ssl_close_notify(&ss->ssl);
    }
    pbl_mutex_unlock(&ss->lock);
  }

  ret = pbl_net_close(s);
  prv_put(ss);

  return ret;
}
