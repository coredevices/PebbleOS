/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"

#include <errno.h>

#include <pbl/kernel/sem.h>
#include <pbl/kernel/time.h>
#include <pbl/net/socket.h>

// The API of the sockets, on the protocol state under the stack's lock. Threads waiting for
// datagrams sleep outside it, on a semaphore of the socket given as they come in.

struct prv_waiter {
  struct pbl_sem sem;
  struct pbl_msgq *q;
  const void *msg;
  // The last message could not be posted
  bool missed;
};

static struct prv_waiter s_waiters[CONFIG_NET_SOCKETS];

static struct pbl_net__sock *prv_get(int s) {
  if (s < 0 || s >= CONFIG_NET_SOCKETS || !pbl_net__socks[s].used) {
    return nullptr;
  }

  return &pbl_net__socks[s];
}

static void prv_post(struct prv_waiter *w) {
  if (w->q != nullptr) {
    w->missed = pbl_msgq_put(w->q, w->msg, PBL_NO_WAIT) != 0;
  }
}

void pbl_net__sock_ready(struct pbl_net__sock *sk) {
  struct prv_waiter *w = &s_waiters[sk - pbl_net__socks];

  pbl_sem_give(&w->sem);
  prv_post(w);
}

bool pbl_net__sock_missed(const struct pbl_net__sock *sk) {
  return s_waiters[sk - pbl_net__socks].missed;
}

int pbl_net_socket(enum pbl_net_family family, enum pbl_net_sock_type type) {
  struct pbl_net__if *nif;
  int s;

  if (family != PBL_NET_IPV4 && family != PBL_NET_IPV6) {
    return -EAFNOSUPPORT;
  }

  if (type != PBL_NET_DGRAM) {
    return -EPROTONOSUPPORT;
  }

  nif = pbl_net__lock();
  if (nif == nullptr) {
    return -ENETDOWN;
  }

  s = pbl_net__udp_open((uint8_t)family);
  if (s >= 0) {
    s_waiters[s] = (struct prv_waiter){0};
    pbl_sem_init(&s_waiters[s].sem, 0U, 1U);
  }

  pbl_net__unlock();

  return s;
}

int pbl_net_bind(int s, const struct pbl_net_sockaddr *addr) {
  struct pbl_net__if *nif = pbl_net__lock();
  struct pbl_net__sock *sk;
  int ret;

  if (nif == nullptr) {
    return -EBADF;
  }

  sk = prv_get(s);
  ret = sk != nullptr ? pbl_net__udp_bind(nif, sk, addr) : -EBADF;

  pbl_net__unlock();

  return ret;
}

int pbl_net_connect(int s, const struct pbl_net_sockaddr *addr) {
  struct pbl_net__if *nif = pbl_net__lock();
  struct pbl_net__sock *sk;
  int ret = 0;

  if (nif == nullptr) {
    return -EBADF;
  }

  sk = prv_get(s);
  if (sk == nullptr) {
    ret = -EBADF;
  } else if (addr->family != sk->family) {
    ret = -EAFNOSUPPORT;
  } else if (addr->port == 0U ||
             (addr->family == PBL_NET_IPV4 ? addr->ipv4.b[0] == 0U
                                           : pbl_net__ipv6_is_unspecified(&addr->ipv6))) {
    ret = -EINVAL;
  } else if (sk->local.port == 0U) {
    ret = pbl_net__udp_bind(nif, sk, &(struct pbl_net_sockaddr){.family = sk->family});
  }

  if (ret == 0) {
    sk->peer = *addr;
    sk->connected = true;
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_sendto(int s, const void *data, size_t len, const struct pbl_net_sockaddr *to) {
  struct pbl_net__if *nif = pbl_net__lock();
  struct pbl_net__sock *sk;
  int ret;

  if (nif == nullptr) {
    return -EBADF;
  }

  sk = prv_get(s);
  if (sk == nullptr) {
    ret = -EBADF;
  } else if (to == nullptr && !sk->connected) {
    ret = -EDESTADDRREQ;
  } else if (!nif->link_up) {
    ret = -ENETDOWN;
  } else {
    ret = pbl_net__udp_send(nif, sk, data, len, to != nullptr ? to : &sk->peer);
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_recvfrom(int s, void *buf, size_t len, struct pbl_net_sockaddr *from,
                     pbl_timeout_t timeout) {
  uint64_t deadline = pbl_uptime_ticks() + timeout.ticks;

  for (;;) {
    struct pbl_net__sock *sk;
    pbl_timeout_t wait = timeout;
    uint64_t now;
    int ret;

    if (pbl_net__lock() == nullptr) {
      return -EBADF;
    }

    sk = prv_get(s);
    ret = sk != nullptr ? pbl_net__udp_recv(sk, buf, len, from) : -EBADF;

    pbl_net__unlock();

    if (ret != -EAGAIN || pbl_timeout_is_no_wait(timeout)) {
      return ret;
    }

    if (!pbl_timeout_is_forever(timeout)) {
      now = pbl_uptime_ticks();
      if (now >= deadline) {
        return -EAGAIN;
      }
      wait = PBL_TICKS((pbl_tick_t)(deadline - now));
    }

    // A datagram, or the socket closing, gives the semaphore; one may also be left from before
    if (pbl_sem_take(&s_waiters[s].sem, wait) != 0) {
      return -EAGAIN;
    }
  }
}

int pbl_net_set_notify(int s, struct pbl_msgq *q, const void *msg) {
  struct pbl_net__sock *sk;
  int ret = 0;

  if (pbl_net__lock() == nullptr) {
    return -EBADF;
  }

  sk = prv_get(s);
  if (sk == nullptr) {
    ret = -EBADF;
  } else {
    s_waiters[s].q = q;
    s_waiters[s].msg = msg;
    s_waiters[s].missed = false;
    // Datagrams that came before would not post
    if (sk->ring_used != 0U) {
      prv_post(&s_waiters[s]);
    }
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_close(int s) {
  struct pbl_net__sock *sk;
  int ret = 0;

  if (pbl_net__lock() == nullptr) {
    return -EBADF;
  }

  sk = prv_get(s);
  if (sk == nullptr) {
    ret = -EBADF;
  } else {
    pbl_net__udp_close(sk);
    s_waiters[s].q = nullptr;
    pbl_sem_give(&s_waiters[s].sem);
  }

  pbl_net__unlock();

  return ret;
}
