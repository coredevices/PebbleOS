/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/net/dns.h>
#include <pbl/net/socket.h>
#include <pbl/net/tls.h>
#include <pbl/util/size.h>

#include <pbl_test.h>

// Stream sockets whose peer is scripted by the test: what the code sends is captured, what it
// receives is queued beforehand, in pieces that each come by a receive of their own, each from a
// time on. A wait for what has not come lets the time it waits pass.

#define FAKE_SOCK_MAX    4
#define FAKE_SOCK_SEGS   96
#define FAKE_SOCK_RX_LEN 8192
#define FAKE_SOCK_TX_LEN 8192
// Waits allowed in a test, so that a loop that never ends fails it
#define FAKE_SOCK_MAX_WAITS 10000

struct fake_sock_seg {
  size_t end;
  uint64_t at;
};

struct fake_sock {
  bool open;
  bool shut;
  bool tls;
  int closes;
  uint8_t family;
  uint8_t rx[FAKE_SOCK_RX_LEN];
  size_t rx_len;
  size_t rx_pos;
  struct fake_sock_seg segs[FAKE_SOCK_SEGS];
  size_t n_segs;
  size_t seg;
  // Once all has been received: 0 for the end of the stream, -EAGAIN to wait, or an error
  int rx_end;
  uint8_t tx[FAKE_SOCK_TX_LEN];
  size_t tx_len;
  // Most taken by a send, 0 for no limit
  size_t tx_max;
  // Sends fail with tx_err once tx_fail_at bytes have been taken, unless it is 0
  int tx_err;
  size_t tx_fail_at;
};

static struct fake_sock s_fs[FAKE_SOCK_MAX];
static uint64_t s_fake_ticks;
static int s_fake_waits;

static int s_fake_socket_err;
static int s_fake_connect_ret[8];
static size_t s_fake_num_connect_ret;
static struct pbl_net_sockaddr s_fake_connects[8];
static size_t s_fake_num_connects;

static int s_fake_resolve_ret[3];
static struct pbl_net_sockaddr s_fake_resolve_addrs[3][4];
static int s_fake_num_resolves;
static char s_fake_resolved[64];
// Time a resolution takes, in ticks
static uint64_t s_fake_resolve_ticks;
// The longest time a resolution was given
static uint64_t s_fake_resolve_timeout;

static int s_fake_accept_ret;

// Called after each send, for a peer that answers what it gets
static void (*s_fake_on_send)(int s);
// Called when a receive finds nothing queued, for a peer that makes its answer then
static void (*s_fake_on_empty)(int s);

#ifdef FAKE_SOCK_TLS
// Sessions that only mark their socket, and carry its bytes as they are
static int s_fake_tls_ret;
static char s_fake_tls_host[64];
static const struct pbl_net_tls_creds *s_fake_tls_creds;
#endif

uint64_t pbl_uptime_ticks(void) {
  return s_fake_ticks;
}

uint64_t pbl_uptime_ms(void) {
  return s_fake_ticks * 1000U / PBL_TICK_HZ;
}

static void fake_sock_reset(void) {
  memset(s_fs, 0, sizeof(s_fs));
  s_fake_ticks = 1000U;
  s_fake_waits = 0;
  s_fake_socket_err = 0;
  s_fake_num_connect_ret = 0U;
  s_fake_num_connects = 0U;
  memset(s_fake_resolve_ret, 0, sizeof(s_fake_resolve_ret));
  s_fake_num_resolves = 0;
  s_fake_resolved[0] = '\0';
  s_fake_resolve_ticks = 0U;
  s_fake_resolve_timeout = 0U;
  s_fake_accept_ret = 0;
  s_fake_on_send = nullptr;
  s_fake_on_empty = nullptr;
#ifdef FAKE_SOCK_TLS
  s_fake_tls_ret = 0;
  s_fake_tls_host[0] = '\0';
  s_fake_tls_creds = nullptr;
#endif
}

static void fake_sock_wait(pbl_timeout_t timeout) {
  pbl_test_assert(++s_fake_waits < FAKE_SOCK_MAX_WAITS);
  s_fake_ticks += pbl_timeout_is_forever(timeout) ? PBL_TICK_HZ * 3600U : timeout.ticks;
}

// Queues @p len bytes to be received by a receive of their own once the uptime is at @p at
[[maybe_unused]] static void fake_sock_rx_at(int s, uint64_t at, const void *data, size_t len) {
  struct fake_sock *f = &s_fs[s];

  pbl_test_assert(f->n_segs < FAKE_SOCK_SEGS);
  pbl_test_assert(f->rx_len + len <= sizeof(f->rx));
  memcpy(&f->rx[f->rx_len], data, len);
  f->rx_len += len;
  f->segs[f->n_segs++] = (struct fake_sock_seg){.end = f->rx_len, .at = at};
}

[[maybe_unused]] static void fake_sock_rx(int s, const void *data, size_t len) {
  fake_sock_rx_at(s, 0U, data, len);
}

[[maybe_unused]] static void fake_sock_rx_str(int s, const char *str) {
  fake_sock_rx(s, str, strlen(str));
}

// Queues @p str in pieces of @p n bytes
[[maybe_unused]] static void fake_sock_rx_split(int s, const char *str, size_t n) {
  for (size_t len = strlen(str); len > 0U;) {
    size_t k = len < n ? len : n;

    fake_sock_rx(s, str, k);
    str += k;
    len -= k;
  }
}

// What has been sent on @p s, NUL-terminated
[[maybe_unused]] static const char *fake_sock_tx_str(int s) {
  struct fake_sock *f = &s_fs[s];

  pbl_test_assert(f->tx_len < sizeof(f->tx));
  f->tx[f->tx_len] = '\0';

  return (const char *)f->tx;
}

[[maybe_unused]] static void fake_sock_connect_ret(int ret) {
  pbl_test_assert(s_fake_num_connect_ret < PBL_ARRAY_SIZE(s_fake_connect_ret));
  s_fake_connect_ret[s_fake_num_connect_ret++] = ret;
}

// Gives @p family @p n addresses 10.0.0.1, ... or 2001:db8::1, ..., or an error for @p n < 0
[[maybe_unused]] static void fake_sock_resolve(enum pbl_net_family family, int n) {
  s_fake_resolve_ret[family] = n;
  for (int i = 0; i < n && i < 4; i++) {
    struct pbl_net_sockaddr *a = &s_fake_resolve_addrs[family][i];

    *a = (struct pbl_net_sockaddr){.family = family};
    if (family == PBL_NET_IPV4) {
      a->ipv4 = (struct pbl_net_ipv4_addr){{10, 0, 0, (uint8_t)(i + 1)}};
    } else {
      a->ipv6 = (struct pbl_net_ipv6_addr){{0x20, 0x01, 0x0d, 0xb8, [15] = (uint8_t)(i + 1)}};
    }
  }
}

[[maybe_unused]] static bool fake_sock_all_closed(void) {
  for (size_t i = 0U; i < FAKE_SOCK_MAX; i++) {
    if (s_fs[i].open) {
      return false;
    }
  }

  return true;
}

int pbl_net_socket(enum pbl_net_family family, enum pbl_net_sock_type type) {
  pbl_test_assert_eq(type, PBL_NET_STREAM);
  if (s_fake_socket_err != 0) {
    return s_fake_socket_err;
  }
  for (int i = 0; i < FAKE_SOCK_MAX; i++) {
    if (!s_fs[i].open) {
      s_fs[i].open = true;
      s_fs[i].family = (uint8_t)family;
      return i;
    }
  }

  return -EMFILE;
}

int pbl_net_connect(int s, const struct pbl_net_sockaddr *addr, pbl_timeout_t timeout) {
  int ret = 0;

  pbl_test_assert(s_fs[s].open);
  pbl_test_assert_eq(addr->family, s_fs[s].family);
  pbl_test_assert(s_fake_num_connects < PBL_ARRAY_SIZE(s_fake_connects));
  s_fake_connects[s_fake_num_connects] = *addr;
  if (s_fake_num_connects < s_fake_num_connect_ret) {
    ret = s_fake_connect_ret[s_fake_num_connects];
  }
  s_fake_num_connects++;
  if (ret == -EAGAIN) {
    fake_sock_wait(timeout);
  }

  return ret;
}

int pbl_net_accept(int s, struct pbl_net_sockaddr *from, pbl_timeout_t timeout) {
  if (s_fake_accept_ret < 0) {
    if (s_fake_accept_ret == -EAGAIN) {
      fake_sock_wait(timeout);
    }
    return s_fake_accept_ret;
  }
  s_fs[s_fake_accept_ret].open = true;

  return s_fake_accept_ret;
}

int pbl_net_send(int s, const void *data, size_t len, pbl_timeout_t timeout) {
  struct fake_sock *f = &s_fs[s];

  pbl_test_assert(f->open);
  if (f->tx_err != 0 && f->tx_len >= f->tx_fail_at) {
    if (f->tx_err == -EAGAIN) {
      fake_sock_wait(timeout);
    }
    return f->tx_err;
  }
  if (f->tx_max != 0U && len > f->tx_max) {
    len = f->tx_max;
  }
  if (f->tx_err != 0 && len > f->tx_fail_at - f->tx_len) {
    len = f->tx_fail_at - f->tx_len;
  }
  pbl_test_assert(f->tx_len + len < sizeof(f->tx));
  memcpy(&f->tx[f->tx_len], data, len);
  f->tx_len += len;
  if (s_fake_on_send != nullptr) {
    s_fake_on_send(s);
  }

  return (int)len;
}

int pbl_net_recv(int s, void *buf, size_t len, pbl_timeout_t timeout) {
  struct fake_sock *f = &s_fs[s];

  pbl_test_assert(f->open);
  if (f->seg == f->n_segs && s_fake_on_empty != nullptr) {
    s_fake_on_empty(s);
  }

  if (f->seg < f->n_segs) {
    struct fake_sock_seg *seg = &f->segs[f->seg];
    size_t n;

    if (seg->at > s_fake_ticks) {
      if (!pbl_timeout_is_forever(timeout) && s_fake_ticks + timeout.ticks < seg->at) {
        fake_sock_wait(timeout);
        return -EAGAIN;
      }
      s_fake_ticks = seg->at;
    }
    n = PBL_MIN(len, seg->end - f->rx_pos);
    memcpy(buf, &f->rx[f->rx_pos], n);
    f->rx_pos += n;
    if (f->rx_pos == seg->end) {
      f->seg++;
    }
    return (int)n;
  }

  if (f->rx_end == -EAGAIN) {
    fake_sock_wait(timeout);
  }

  return f->rx_end;
}

int pbl_net_shutdown(int s) {
  s_fs[s].shut = true;

  return 0;
}

int pbl_net_close(int s) {
  pbl_test_assert(s_fs[s].open);
  s_fs[s].open = false;
  s_fs[s].closes++;

  return 0;
}

int pbl_net_resolve(const char *name, enum pbl_net_family family, struct pbl_net_sockaddr *addrs,
                    size_t max, pbl_timeout_t timeout) {
  int ret = s_fake_resolve_ret[family];

  s_fake_num_resolves++;
  s_fake_resolve_timeout = PBL_MAX(s_fake_resolve_timeout, timeout.ticks);
  (void)snprintf(s_fake_resolved, sizeof(s_fake_resolved), "%s", name);
  s_fake_ticks += s_fake_resolve_ticks;
  if (ret == 0) {
    return -ENOENT;
  }
  if (ret > 0) {
    ret = PBL_MIN(ret, (int)max);
    memcpy(addrs, s_fake_resolve_addrs[family], (size_t)ret * sizeof(*addrs));
  }

  return ret;
}

#ifdef FAKE_SOCK_TLS

int pbl_net_tls_connect(int s, const char *host, const struct pbl_net_tls_creds *creds,
                        pbl_timeout_t timeout) {
  pbl_test_assert(s_fs[s].open);
  (void)snprintf(s_fake_tls_host, sizeof(s_fake_tls_host), "%s", host);
  s_fake_tls_creds = creds;
  s_fs[s].tls = s_fake_tls_ret == 0;

  return s_fake_tls_ret;
}

int pbl_net_tls_accept(int s, const struct pbl_net_tls_creds *creds, pbl_timeout_t timeout) {
  pbl_test_assert(s_fs[s].open);
  s_fake_tls_creds = creds;
  s_fs[s].tls = s_fake_tls_ret == 0;

  return s_fake_tls_ret;
}

int pbl_net_tls_send(int s, const void *data, size_t len, pbl_timeout_t timeout) {
  pbl_test_assert(s_fs[s].tls);

  return pbl_net_send(s, data, len, timeout);
}

int pbl_net_tls_recv(int s, void *buf, size_t len, pbl_timeout_t timeout) {
  pbl_test_assert(s_fs[s].tls);

  return pbl_net_recv(s, buf, len, timeout);
}

int pbl_net_tls_close(int s) {
  s_fs[s].tls = false;

  return pbl_net_close(s);
}
#endif
