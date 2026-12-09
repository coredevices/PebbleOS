/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "stream.h"

#include <errno.h>

#include <pbl/kernel/time.h>
#include <pbl/net/socket.h>
#include <pbl/net/tls.h>

void pbl_net__stream_deadline(struct pbl_net__stream *st, pbl_timeout_t timeout) {
  st->timeout = timeout;
  st->deadline = pbl_timeout_is_forever(timeout) ? UINT64_MAX : pbl_uptime_ticks() + timeout.ticks;
}

int pbl_net__stream_left(const struct pbl_net__stream *st, pbl_timeout_t *left) {
  uint64_t now;

  if (st->deadline == UINT64_MAX) {
    *left = PBL_FOREVER;
    return 0;
  }

  now = pbl_uptime_ticks();
  if (now >= st->deadline) {
    return -ETIMEDOUT;
  }
  *left = PBL_TICKS((pbl_tick_t)(st->deadline - now));

  return 0;
}

static int prv_wait(struct pbl_net__stream *st, pbl_timeout_t *left) {
  if (st->idle) {
    pbl_net__stream_deadline(st, st->timeout);
  }

  return pbl_net__stream_left(st, left);
}

int pbl_net__stream_recv(struct pbl_net__stream *st, void *buf, size_t len) {
  pbl_timeout_t left;
  int ret = prv_wait(st, &left);

  if (ret != 0) {
    return ret;
  }

#ifdef CONFIG_NET_TLS
  ret = st->tls ? pbl_net_tls_recv(st->s, buf, len, left) : pbl_net_recv(st->s, buf, len, left);
#else
  ret = pbl_net_recv(st->s, buf, len, left);
#endif
  return ret == -EAGAIN ? -ETIMEDOUT : ret;
}

int pbl_net__stream_send(struct pbl_net__stream *st, const void *data, size_t len) {
  const uint8_t *p = data;

  while (len > 0U) {
    pbl_timeout_t left;
    int ret = prv_wait(st, &left);

    if (ret != 0) {
      return ret;
    }

#ifdef CONFIG_NET_TLS
    ret = st->tls ? pbl_net_tls_send(st->s, p, len, left) : pbl_net_send(st->s, p, len, left);
#else
    ret = pbl_net_send(st->s, p, len, left);
#endif
    if (ret < 0) {
      return ret == -EAGAIN ? -ETIMEDOUT : ret;
    }
    p += ret;
    len -= (size_t)ret;
  }

  return 0;
}

int pbl_net__stream_close(struct pbl_net__stream *st) {
#ifdef CONFIG_NET_TLS
  if (st->tls) {
    return pbl_net_tls_close(st->s);
  }
#endif

  return pbl_net_close(st->s);
}
