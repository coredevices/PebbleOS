/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"

#include <errno.h>
#include <string.h>

#include <pbl/kernel/sem.h>
#include <pbl/kernel/time.h>
#include <pbl/net/socket.h>

// The API of the sockets: descriptors over UDP sockets and TCP connections, whose state is under
// the stack's lock. Threads waiting sleep outside it, on a semaphore of the socket given whenever
// something changes for it, or on one of their own for pbl_net_poll(), given whenever something
// changes for any socket they wait for.

struct prv_sock {
  bool used;
  uint8_t type;
  // UDP socket or TCP connection
  int8_t id;
  // Threads sleeping on sem: the slot is not reused until they are gone
  uint8_t waiters;
  struct pbl_sem sem;
  struct pbl_msgq *q;
  const void *msg;
  // The last message could not be posted
  bool missed;
#ifdef CONFIG_NET_BSD_SOCKETS
  struct pbl_net__bsd_sock bsd;
#endif
};

struct prv_poller {
  struct pbl_sem sem;
  const struct pbl_net_pollfd *fds;
  size_t n;
  struct prv_poller *next;
};

static struct prv_sock s_socks[CONFIG_NET_SOCKETS];
static struct prv_poller *s_pollers;

void pbl_net__sock_reset(void) {
  memset(s_socks, 0, sizeof(s_socks));
  s_pollers = nullptr;
}

static struct prv_sock *prv_get(int s) {
  if (s < 0 || s >= CONFIG_NET_SOCKETS || !s_socks[s].used) {
    return nullptr;
  }

  return &s_socks[s];
}

static struct pbl_net__sock *prv_udp(const struct prv_sock *so) {
  return &pbl_net__socks[so->id];
}

static void prv_post(struct prv_sock *so) {
  if (so->q != nullptr) {
    so->missed = pbl_msgq_put(so->q, so->msg, PBL_NO_WAIT) != 0;
  }
}

static void prv_wake_pollers(int fd) {
  for (struct prv_poller *p = s_pollers; p != nullptr; p = p->next) {
    for (size_t i = 0U; i < p->n; i++) {
      if (p->fds[i].fd == fd) {
        pbl_sem_give(&p->sem);
        break;
      }
    }
  }
}

void pbl_net__sock_event(int fd) {
  struct prv_sock *so = prv_get(fd);

  if (so == nullptr) {
    return;
  }

  pbl_sem_give(&so->sem);
  prv_post(so);
  prv_wake_pollers(fd);
}

bool pbl_net__sock_missed(int fd) {
  const struct prv_sock *so = prv_get(fd);

  return so != nullptr && so->missed;
}

static int prv_alloc(void) {
  for (int i = 0; i < CONFIG_NET_SOCKETS; i++) {
    if (!s_socks[i].used && s_socks[i].waiters == 0U) {
      return i;
    }
  }

  return -EMFILE;
}

static void prv_init(int fd, uint8_t type, int id) {
  struct prv_sock *so = &s_socks[fd];

  *so = (struct prv_sock){.used = true, .type = type, .id = (int8_t)id};
  pbl_sem_init(&so->sem, 0U, 1U);
}

// Repeats @p op under the lock until it is done or the time is up: it returns -EAGAIN while it
// has to wait, for an event of the socket
static int prv_wait(int s, pbl_timeout_t timeout, int (*op)(struct prv_sock *so, void *arg),
                    void *arg) {
  uint64_t deadline = pbl_uptime_ticks() + timeout.ticks;
  int ret;

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  for (;;) {
    struct prv_sock *so = prv_get(s);
    pbl_timeout_t wait = timeout;
    uint64_t now;
    bool timed_out;

    ret = so != nullptr ? op(so, arg) : -EBADF;
    if (ret != -EAGAIN || pbl_timeout_is_no_wait(timeout)) {
      break;
    }

    if (!pbl_timeout_is_forever(timeout)) {
      now = pbl_uptime_ticks();
      if (now >= deadline) {
        break;
      }
      wait = PBL_TICKS((pbl_tick_t)(deadline - now));
    }

    so->waiters++;
    pbl_net__unlock();
    // One may also be left from before
    timed_out = pbl_sem_take(&so->sem, wait) != 0;
    (void)pbl_net__lock();
    so->waiters--;

    if (!so->used) {
      // Closed: the next waiter wakes too
      if (so->waiters != 0U) {
        pbl_sem_give(&so->sem);
      }
      ret = -EBADF;
      break;
    }

    if (timed_out) {
      ret = -EAGAIN;
      break;
    }
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_socket(enum pbl_net_family family, enum pbl_net_sock_type type) {
  int fd, id;

  if (family != PBL_NET_IPV4 && family != PBL_NET_IPV6) {
    return -EAFNOSUPPORT;
  }

  if (type != PBL_NET_DGRAM && type != PBL_NET_STREAM) {
    return -EPROTONOSUPPORT;
  }

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }

  fd = prv_alloc();
  if (fd >= 0) {
    id = type == PBL_NET_DGRAM ? pbl_net__udp_open((uint8_t)family, fd)
                               : pbl_net__tcp_open((uint8_t)family, fd);
    if (id >= 0) {
      prv_init(fd, (uint8_t)type, id);
    } else {
      fd = id;
    }
  }

  pbl_net__unlock();

  return fd;
}

int pbl_net_bind(int s, const struct pbl_net_sockaddr *addr) {
  bool locked = pbl_net__lock();
  struct prv_sock *so;
  int ret;

  if (!locked) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type == PBL_NET_DGRAM) {
    ret = pbl_net__udp_bind(prv_udp(so), addr);
  } else {
    ret = pbl_net__tcp_bind(so->id, addr);
  }

  pbl_net__unlock();

  return ret;
}

static int prv_udp_connect(struct pbl_net__sock *sk, const struct pbl_net_sockaddr *addr) {
  int ret = 0;

  if (addr->family != sk->family) {
    return -EAFNOSUPPORT;
  }

  if (addr->port == 0U ||
      (addr->family == PBL_NET_IPV4 ? addr->ipv4.b[0] == 0U
                                    : pbl_net__ipv6_is_unspecified(&addr->ipv6))) {
    return -EINVAL;
  }

  if (sk->local.port == 0U) {
    ret = pbl_net__udp_bind(sk, &(struct pbl_net_sockaddr){.family = sk->family});
  }

  if (ret == 0) {
    sk->peer = *addr;
    sk->connected = true;
  }

  return ret;
}

static int prv_connected(struct prv_sock *so, void *arg) {
  int ret = pbl_net__tcp_status(so->id);

  return ret == -EINPROGRESS ? -EAGAIN : ret;
}

int pbl_net_connect(int s, const struct pbl_net_sockaddr *addr, pbl_timeout_t timeout) {
  bool locked = pbl_net__lock();
  struct prv_sock *so;
  int ret;

  if (!locked) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type == PBL_NET_DGRAM) {
    ret = prv_udp_connect(prv_udp(so), addr);
  } else {
    ret = pbl_net__tcp_connect(so->id, addr);
  }

  pbl_net__unlock();

  if (ret != 0 || so->type == PBL_NET_DGRAM) {
    return ret;
  }

  if (pbl_timeout_is_no_wait(timeout)) {
    return -EINPROGRESS;
  }

  ret = prv_wait(s, timeout, prv_connected, nullptr);

  return ret == -EAGAIN ? -ETIMEDOUT : ret;
}

int pbl_net_listen(int s, int backlog) {
  bool locked = pbl_net__lock();
  struct prv_sock *so;
  int ret;

  if (!locked) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type != PBL_NET_STREAM) {
    ret = -EOPNOTSUPP;
  } else {
    ret = pbl_net__tcp_listen(so->id, backlog);
  }

  pbl_net__unlock();

  return ret;
}

struct accept_arg {
  struct pbl_net_sockaddr *from;
};

static int prv_accept(struct prv_sock *so, void *arg) {
  struct accept_arg *a = arg;
  int fd, id;

  if (so->type != PBL_NET_STREAM) {
    return -EOPNOTSUPP;
  }
  if (pbl_net__tcp_conns[so->id].state != PBL_NET__TCP_LISTEN) {
    return -EINVAL;
  }

  fd = prv_alloc();
  if (fd < 0) {
    return fd;
  }

  id = pbl_net__tcp_accept(so->id, fd, a->from);
  if (id >= 0) {
    prv_init(fd, PBL_NET_STREAM, id);
    return fd;
  }

  return id;
}

int pbl_net_accept(int s, struct pbl_net_sockaddr *from, pbl_timeout_t timeout) {
  struct accept_arg a = {.from = from};

  return prv_wait(s, timeout, prv_accept, &a);
}

struct io_arg {
  void *buf;
  size_t len;
  struct pbl_net_sockaddr *from;
  bool trunc;
};

static int prv_send(struct prv_sock *so, void *arg) {
  struct io_arg *io = arg;

  if (so->type == PBL_NET_DGRAM) {
    struct pbl_net__sock *sk = prv_udp(so);

    if (!sk->connected) {
      return -ENOTCONN;
    }
    return pbl_net__udp_send(sk, io->buf, io->len, &sk->peer);
  }

  return pbl_net__tcp_send(so->id, io->buf, io->len);
}

int pbl_net_send(int s, const void *data, size_t len, pbl_timeout_t timeout) {
  struct io_arg io = {.buf = (void *)data, .len = len};

  return prv_wait(s, timeout, prv_send, &io);
}

static int prv_recv(struct prv_sock *so, void *arg) {
  struct io_arg *io = arg;
  int ret;

  if (so->type == PBL_NET_DGRAM) {
    return pbl_net__udp_recv(prv_udp(so), io->buf, io->len, io->from, io->trunc);
  }

  ret = pbl_net__tcp_recv(so->id, io->buf, io->len);
  if (ret >= 0 && io->from != nullptr) {
    (void)pbl_net__tcp_peer(so->id, io->from);
  }

  return ret;
}

int pbl_net_recv(int s, void *buf, size_t len, pbl_timeout_t timeout) {
  struct io_arg io = {.buf = buf, .len = len};

  return prv_wait(s, timeout, prv_recv, &io);
}

int pbl_net__sock_recvfrom(int s, void *buf, size_t len, struct pbl_net_sockaddr *from,
                           pbl_timeout_t timeout, bool trunc) {
  struct io_arg io = {.buf = buf, .len = len, .from = from, .trunc = trunc};

  return prv_wait(s, timeout, prv_recv, &io);
}

int pbl_net_recvfrom(int s, void *buf, size_t len, struct pbl_net_sockaddr *from,
                     pbl_timeout_t timeout) {
  return pbl_net__sock_recvfrom(s, buf, len, from, timeout, false);
}

int pbl_net_sendto(int s, const void *data, size_t len, const struct pbl_net_sockaddr *to) {
  bool locked = pbl_net__lock();
  struct prv_sock *so;
  struct pbl_net__sock *sk;
  int ret;

  if (!locked) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type != PBL_NET_DGRAM) {
    ret = -EOPNOTSUPP;
  } else if (sk = prv_udp(so), to == nullptr && !sk->connected) {
    ret = -EDESTADDRREQ;
  } else {
    ret = pbl_net__udp_send(sk, data, len, to != nullptr ? to : &sk->peer);
  }

  pbl_net__unlock();

  return ret;
}

static int prv_get_addr(int s, struct pbl_net_sockaddr *addr, bool peer) {
  bool locked = pbl_net__lock();
  const struct prv_sock *so;
  int ret = 0;

  if (!locked) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type == PBL_NET_DGRAM) {
    const struct pbl_net__sock *sk = prv_udp(so);

    if (!peer) {
      *addr = sk->local;
    } else if (sk->connected) {
      *addr = sk->peer;
    } else {
      ret = -ENOTCONN;
    }
  } else if (peer) {
    ret = pbl_net__tcp_peer(so->id, addr);
  } else {
    pbl_net__tcp_local(so->id, addr);
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_get_local(int s, struct pbl_net_sockaddr *addr) {
  return prv_get_addr(s, addr, false);
}

int pbl_net_get_peer(int s, struct pbl_net_sockaddr *addr) {
  return prv_get_addr(s, addr, true);
}

int pbl_net_bind_to_if(int s, int ifindex) {
  bool locked = pbl_net__lock();
  struct prv_sock *so;
  int ret = 0;

  if (!locked) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (ifindex < 0 || ifindex > UINT8_MAX ||
             (ifindex != 0 && pbl_net__if_get((uint8_t)ifindex) == nullptr)) {
    ret = -ENODEV;
  } else if (so->type == PBL_NET_DGRAM) {
    prv_udp(so)->ifindex = (uint8_t)ifindex;
  } else {
    ret = pbl_net__tcp_bind_to_if(so->id, (uint8_t)ifindex);
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_shutdown(int s) {
  bool locked = pbl_net__lock();
  struct prv_sock *so;
  int ret;

  if (!locked) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type != PBL_NET_STREAM) {
    ret = -EOPNOTSUPP;
  } else {
    ret = pbl_net__tcp_shutdown(so->id);
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_set_notify(int s, struct pbl_msgq *q, const void *msg) {
  struct prv_sock *so;
  int ret = 0;

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else {
    so->q = q;
    so->msg = msg;
    so->missed = false;
    // What came before would not post; a stream socket may have changed in any way
    if (so->type != PBL_NET_DGRAM || prv_udp(so)->ring_used != 0U) {
      prv_post(so);
    }
  }

  pbl_net__unlock();

  return ret;
}

static int prv_membership(int s, const struct pbl_net_sockaddr *group, bool join) {
  struct prv_sock *so;
  int ret;

  if (group == nullptr) {
    return -EINVAL;
  }

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type != PBL_NET_DGRAM) {
    ret = -EOPNOTSUPP;
  } else if (join) {
    ret = pbl_net__udp_join(prv_udp(so), group);
  } else {
    ret = pbl_net__udp_leave(prv_udp(so), group);
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_join(int s, const struct pbl_net_sockaddr *group) {
  return prv_membership(s, group, true);
}

int pbl_net_leave(int s, const struct pbl_net_sockaddr *group) {
  return prv_membership(s, group, false);
}

int pbl_net_set_keepalive(int s, const struct pbl_net_keepalive *ka) {
  struct prv_sock *so;
  int ret = 0;

  if (ka != nullptr && (ka->idle_s == 0U || ka->interval_s == 0U || ka->count == 0U)) {
    return -EINVAL;
  }

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type != PBL_NET_STREAM) {
    ret = -EOPNOTSUPP;
  } else {
    pbl_net__tcp_set_keepalive(so->id, ka);
  }

  pbl_net__unlock();

  return ret;
}

int pbl_net_set_nodelay(int s, bool on) {
  struct prv_sock *so;
  int ret = 0;

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else if (so->type != PBL_NET_STREAM) {
    ret = -EOPNOTSUPP;
  } else {
    pbl_net__tcp_set_nodelay(so->id, on);
  }

  pbl_net__unlock();

  return ret;
}

static uint8_t prv_ready(const struct prv_sock *so) {
  if (so->type == PBL_NET_DGRAM) {
    return (prv_udp(so)->ring_used != 0U ? PBL_NET_POLLIN : 0U) | PBL_NET_POLLOUT;
  }

  return pbl_net__tcp_poll(so->id);
}

static int prv_poll_scan(struct pbl_net_pollfd *fds, size_t n) {
  int ready = 0;

  for (size_t i = 0U; i < n; i++) {
    const struct prv_sock *so;

    fds[i].revents = 0U;
    if (fds[i].fd < 0) {
      continue;
    }

    so = prv_get(fds[i].fd);
    fds[i].revents = so == nullptr
                         ? PBL_NET_POLLNVAL
                         : prv_ready(so) & (fds[i].events | PBL_NET_POLLERR | PBL_NET_POLLHUP);
    if (fds[i].revents != 0U) {
      ready++;
    }
  }

  return ready;
}

int pbl_net_poll(struct pbl_net_pollfd *fds, size_t n, pbl_timeout_t timeout) {
  uint64_t deadline = pbl_uptime_ticks() + timeout.ticks;
  struct prv_poller self = {.fds = fds, .n = n};
  int ready;

  if (fds == nullptr && n != 0U) {
    return -EINVAL;
  }

  pbl_sem_init(&self.sem, 0U, 1U);

  if (!pbl_net__lock()) {
    return -ENETDOWN;
  }
  self.next = s_pollers;
  s_pollers = &self;

  for (;;) {
    pbl_timeout_t wait = timeout;
    uint64_t now;

    ready = prv_poll_scan(fds, n);
    if (ready != 0 || pbl_timeout_is_no_wait(timeout)) {
      break;
    }

    if (!pbl_timeout_is_forever(timeout)) {
      now = pbl_uptime_ticks();
      if (now >= deadline) {
        break;
      }
      wait = PBL_TICKS((pbl_tick_t)(deadline - now));
    }

    pbl_net__unlock();
    // Given by any event since the scan, so none is missed
    (void)pbl_sem_take(&self.sem, wait);
    (void)pbl_net__lock();
  }

  for (struct prv_poller **pp = &s_pollers; *pp != nullptr; pp = &(*pp)->next) {
    if (*pp == &self) {
      *pp = self.next;
      break;
    }
  }

  pbl_net__unlock();

  return ready;
}

#ifdef CONFIG_NET_BSD_SOCKETS
struct pbl_net__bsd_sock *pbl_net__sock_bsd(int s, uint8_t *type) {
  struct prv_sock *so = prv_get(s);

  if (so == nullptr) {
    return nullptr;
  }

  *type = so->type;

  return &so->bsd;
}

int pbl_net__sock_error(int s) {
  const struct prv_sock *so = prv_get(s);
  int ret;

  if (so == nullptr || so->type != PBL_NET_STREAM) {
    return 0;
  }

  ret = pbl_net__tcp_status(so->id);

  return ret == -EINPROGRESS || ret == -ENOTCONN ? 0 : ret;
}
#endif

int pbl_net_close(int s) {
  bool locked = pbl_net__lock();
  struct prv_sock *so;
  int ret = 0;

  if (!locked) {
    return -EBADF;
  }

  so = prv_get(s);
  if (so == nullptr) {
    ret = -EBADF;
  } else {
    if (so->type == PBL_NET_DGRAM) {
      pbl_net__udp_close(prv_udp(so));
    } else {
      pbl_net__tcp_close(so->id);
    }
    so->used = false;
    so->q = nullptr;
    // A thread waiting on it wakes to find it closed
    pbl_sem_give(&so->sem);
    prv_wake_pollers(s);
  }

  pbl_net__unlock();

  return ret;
}
