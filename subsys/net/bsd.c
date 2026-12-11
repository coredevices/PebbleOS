/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"

#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/malloc.h>
#include <pbl/net/bsd.h>
#include <pbl/net/dns.h>
#include <pbl/net/net.h>
#include <pbl/net/socket.h>
#include <pbl/util/size.h>

// The sockets under their standard names: each call turns its arguments into those of the socket
// API, calls it, and gives its error in errno. What that API has no place for, whether a socket
// waits and for how long, is kept with the socket.

#define KA_IDLE_S     7200U
#define KA_INTERVAL_S 75U
#define KA_COUNT      9U

// Addresses of a family getaddrinfo() gives at most
#define AI_ADDRS 4U

const struct in6_addr pbl_net_bsd_in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr pbl_net_bsd_in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

static int prv_fail(int err) {
  errno = -err;

  return -1;
}

static int prv_ret(int ret) {
  return ret < 0 ? prv_fail(ret) : ret;
}

static_assert(sizeof(struct sockaddr) == sizeof(struct sockaddr_in));

static int prv_to_addr(const struct sockaddr *sa, socklen_t len, struct pbl_net_sockaddr *addr) {
  if (sa == nullptr || len < sizeof(sa->sa_family)) {
    return -EINVAL;
  }

  if (sa->sa_family == AF_INET) {
    struct sockaddr_in in;

    if (len < sizeof(in)) {
      return -EINVAL;
    }
    memcpy(&in, sa, sizeof(in));
    *addr = (struct pbl_net_sockaddr){.family = PBL_NET_IPV4, .port = ntohs(in.sin_port)};
    memcpy(addr->ipv4.b, &in.sin_addr, sizeof(addr->ipv4.b));

    return 0;
  }

  if (sa->sa_family == AF_INET6) {
    struct sockaddr_in6 in6;

    if (len < sizeof(in6)) {
      return -EINVAL;
    }
    memcpy(&in6, sa, sizeof(in6));
    if (in6.sin6_scope_id > UINT8_MAX) {
      return -EINVAL;
    }
    *addr = (struct pbl_net_sockaddr){
      .family = PBL_NET_IPV6,
      .scope = (uint8_t)in6.sin6_scope_id,
      .port = ntohs(in6.sin6_port)
    };
    memcpy(addr->ipv6.b, &in6.sin6_addr, sizeof(addr->ipv6.b));

    return 0;
  }

  return -EAFNOSUPPORT;
}

static socklen_t prv_from_addr(const struct pbl_net_sockaddr *addr, struct sockaddr_storage *ss) {
  memset(ss, 0, sizeof(*ss));

  if (addr->family == PBL_NET_IPV4) {
    struct sockaddr_in in = {.sin_family = AF_INET, .sin_port = htons(addr->port)};

    memcpy(&in.sin_addr, addr->ipv4.b, sizeof(addr->ipv4.b));
    memcpy(ss, &in, sizeof(in));

    return sizeof(in);
  } else {
    struct sockaddr_in6 in6 = {
      .sin6_family = AF_INET6,
      .sin6_port = htons(addr->port),
      .sin6_scope_id = addr->scope
    };

    memcpy(&in6.sin6_addr, addr->ipv6.b, sizeof(addr->ipv6.b));
    memcpy(ss, &in6, sizeof(in6));

    return sizeof(in6);
  }
}

// Gives @p addr to the caller, cut to the room it has
static void prv_put_addr(const struct pbl_net_sockaddr *addr, struct sockaddr *sa, socklen_t *len) {
  struct sockaddr_storage ss;
  socklen_t n;

  if (sa == nullptr || len == nullptr) {
    return;
  }

  n = prv_from_addr(addr, &ss);
  memcpy(sa, &ss, PBL_MIN(n, *len));
  *len = n;
}

// What is kept with socket @p s, and its type
static int prv_get(int s, struct pbl_net__bsd_sock *bsd, uint8_t *type) {
  const struct pbl_net__bsd_sock *p;

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  p = pbl_net__sock_bsd(s, type);
  if (p != nullptr) {
    *bsd = *p;
  }

  pbl_net__unlock();

  return p != nullptr ? 0 : -EBADF;
}

static int prv_set(int s, const struct pbl_net__bsd_sock *bsd) {
  struct pbl_net__bsd_sock *p;
  uint8_t type;

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  p = pbl_net__sock_bsd(s, &type);
  if (p != nullptr) {
    *p = *bsd;
  }

  pbl_net__unlock();

  return p != nullptr ? 0 : -EBADF;
}

static pbl_timeout_t prv_timeout(bool no_wait, uint32_t ms) {
  if (no_wait) {
    return PBL_NO_WAIT;
  }

  return ms == 0U ? PBL_FOREVER : PBL_MSEC(ms);
}

int pbl_net_bsd_socket(int domain, int type, int protocol) {
  enum pbl_net_family family;
  enum pbl_net_sock_type sock_type;

  if (domain == AF_INET) {
    family = PBL_NET_IPV4;
  } else if (domain == AF_INET6) {
    family = PBL_NET_IPV6;
  } else {
    return prv_fail(-EAFNOSUPPORT);
  }

  if (type == SOCK_STREAM && (protocol == 0 || protocol == IPPROTO_TCP)) {
    sock_type = PBL_NET_STREAM;
  } else if (type == SOCK_DGRAM && (protocol == 0 || protocol == IPPROTO_UDP)) {
    sock_type = PBL_NET_DGRAM;
  } else {
    return prv_fail(-EPROTONOSUPPORT);
  }

  return prv_ret(pbl_net_socket(family, sock_type));
}

int pbl_net_bsd_bind(int s, const struct sockaddr *sa, socklen_t len) {
  struct pbl_net_sockaddr addr;
  int ret = prv_to_addr(sa, len, &addr);

  if (ret != 0) {
    return prv_fail(ret);
  }

  return prv_ret(pbl_net_bind(s, &addr));
}

int pbl_net_bsd_connect(int s, const struct sockaddr *sa, socklen_t len) {
  struct pbl_net__bsd_sock bsd;
  struct pbl_net_sockaddr addr;
  uint8_t type;
  int ret = prv_get(s, &bsd, &type);

  if (ret != 0) {
    return prv_fail(ret);
  }

  ret = prv_to_addr(sa, len, &addr);
  if (ret != 0) {
    return prv_fail(ret);
  }

  return prv_ret(pbl_net_connect(s, &addr, prv_timeout(bsd.nonblock, bsd.snd_ms)));
}

int pbl_net_bsd_listen(int s, int backlog) {
  return prv_ret(pbl_net_listen(s, backlog));
}

int pbl_net_bsd_accept(int s, struct sockaddr *sa, socklen_t *len) {
  struct pbl_net__bsd_sock bsd;
  struct pbl_net_sockaddr from;
  uint8_t type;
  int ret = prv_get(s, &bsd, &type);
  int fd;

  if (ret != 0) {
    return prv_fail(ret);
  }

  fd = pbl_net_accept(s, &from, prv_timeout(bsd.nonblock, bsd.rcv_ms));
  if (fd < 0) {
    return prv_fail(fd);
  }

  // The connection has the options the stack gave it from its listener
  (void)prv_set(fd, &(struct pbl_net__bsd_sock){
                      .keepalive = bsd.keepalive,
                      .nodelay = bsd.nodelay,
                      .ka = bsd.ka
                    });
  prv_put_addr(&from, sa, len);

  return fd;
}

ssize_t pbl_net_bsd_sendto(int s, const void *data, size_t len, int flags,
                           const struct sockaddr *to, socklen_t to_len) {
  struct pbl_net__bsd_sock bsd;
  struct pbl_net_sockaddr addr;
  uint8_t type;
  int ret = prv_get(s, &bsd, &type);

  if (ret != 0) {
    return prv_fail(ret);
  }

  if ((flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL)) != 0) {
    return prv_fail(-EOPNOTSUPP);
  }

  if (to == nullptr || type == PBL_NET_STREAM) {
    return prv_ret(pbl_net_send(
        s, data, len, prv_timeout(bsd.nonblock || (flags & MSG_DONTWAIT) != 0, bsd.snd_ms)));
  }

  ret = prv_to_addr(to, to_len, &addr);
  if (ret != 0) {
    return prv_fail(ret);
  }

  return prv_ret(pbl_net_sendto(s, data, len, &addr));
}

ssize_t pbl_net_bsd_recvfrom(int s, void *buf, size_t len, int flags, struct sockaddr *sa,
                             socklen_t *sa_len) {
  struct pbl_net__bsd_sock bsd;
  struct pbl_net_sockaddr from;
  uint8_t type;
  int ret = prv_get(s, &bsd, &type);

  if (ret != 0) {
    return prv_fail(ret);
  }

  if ((flags & ~MSG_DONTWAIT) != 0) {
    return prv_fail(-EOPNOTSUPP);
  }

  ret = pbl_net__sock_recvfrom(s, buf, len, &from,
                               prv_timeout(bsd.nonblock || (flags & MSG_DONTWAIT) != 0, bsd.rcv_ms),
                               true);
  if (ret < 0) {
    return prv_fail(ret);
  }

  // A stream at its end has no peer to tell any more
  if (type == PBL_NET_DGRAM || pbl_net_get_peer(s, &from) == 0) {
    prv_put_addr(&from, sa, sa_len);
  } else if (sa_len != nullptr) {
    *sa_len = 0U;
  }

  return ret;
}

int pbl_net_bsd_shutdown(int s, int how) {
  struct pbl_net__bsd_sock bsd;
  uint8_t type;
  int ret;

  if (how == SHUT_RD) {
    ret = prv_get(s, &bsd, &type);
  } else if (how == SHUT_WR || how == SHUT_RDWR) {
    ret = pbl_net_shutdown(s);
  } else {
    ret = -EINVAL;
  }

  return prv_ret(ret);
}

int pbl_net_bsd_close(int s) {
  return prv_ret(pbl_net_close(s));
}

int pbl_net_bsd_getsockname(int s, struct sockaddr *sa, socklen_t *len) {
  struct pbl_net_sockaddr addr;
  int ret = pbl_net_get_local(s, &addr);

  if (ret != 0) {
    return prv_fail(ret);
  }

  prv_put_addr(&addr, sa, len);

  return 0;
}

int pbl_net_bsd_getpeername(int s, struct sockaddr *sa, socklen_t *len) {
  struct pbl_net_sockaddr addr;
  int ret = pbl_net_get_peer(s, &addr);

  if (ret != 0) {
    return prv_fail(ret);
  }

  prv_put_addr(&addr, sa, len);

  return 0;
}

static struct pbl_net_keepalive prv_keepalive(const struct pbl_net__bsd_sock *bsd) {
  return (struct pbl_net_keepalive){
    .idle_s = bsd->ka.idle_s != 0U ? bsd->ka.idle_s : KA_IDLE_S,
    .interval_s = bsd->ka.interval_s != 0U ? bsd->ka.interval_s : KA_INTERVAL_S,
    .count = bsd->ka.count != 0U ? bsd->ka.count : KA_COUNT,
  };
}

static struct timeval prv_ms_to_timeval(uint32_t ms) {
  return (struct timeval){
    .tv_sec = (time_t)(ms / 1000U),
    .tv_usec = (suseconds_t)((ms % 1000U) * 1000U)
  };
}

// Milliseconds of @p tv, rounded up: -EDOM for a time that is not one or too long
static int prv_timeval_to_ms(const struct timeval *tv, uint32_t *ms) {
  uint64_t v;

  if (tv->tv_sec < 0 || tv->tv_usec < 0 || tv->tv_usec >= 1000000) {
    return -EDOM;
  }

  v = (uint64_t)tv->tv_sec * 1000U + ((uint64_t)tv->tv_usec + 999U) / 1000U;
  if (v > INT32_MAX) {
    return -EDOM;
  }

  *ms = (uint32_t)v;

  return 0;
}

static int prv_get_value(void *val, socklen_t *len, const void *v, size_t size) {
  if (val == nullptr || len == nullptr || *len < size) {
    return -EINVAL;
  }

  memcpy(val, v, size);
  *len = (socklen_t)size;

  return 0;
}

int pbl_net_bsd_getsockopt(int s, int level, int name, void *val, socklen_t *len) {
  struct pbl_net__bsd_sock bsd;
  struct pbl_net_sockaddr local;
  struct pbl_net_keepalive ka;
  struct timeval tv;
  uint8_t type;
  int ret = prv_get(s, &bsd, &type);
  int v;

  if (ret != 0) {
    return prv_fail(ret);
  }
  ka = prv_keepalive(&bsd);

  if (level == SOL_SOCKET) {
    switch (name) {
      case SO_RCVTIMEO:
      case SO_SNDTIMEO:
        tv = prv_ms_to_timeval(name == SO_RCVTIMEO ? bsd.rcv_ms : bsd.snd_ms);
        return prv_ret(prv_get_value(val, len, &tv, sizeof(tv)));
      case SO_TYPE:
        v = type == PBL_NET_STREAM ? SOCK_STREAM : SOCK_DGRAM;
        break;
      case SO_PROTOCOL:
        v = type == PBL_NET_STREAM ? IPPROTO_TCP : IPPROTO_UDP;
        break;
      case SO_DOMAIN:
        ret = pbl_net_get_local(s, &local);
        if (ret != 0) {
          return prv_fail(ret);
        }
        v = local.family == PBL_NET_IPV4 ? AF_INET : AF_INET6;
        break;
      case SO_ERROR:
        if (!pbl_net__lock()) {
          return prv_fail(-EBADF);
        }
        v = -pbl_net__sock_error(s);
        pbl_net__unlock();
        break;
      case SO_KEEPALIVE:
        v = bsd.keepalive ? 1 : 0;
        break;
      case SO_REUSEADDR:
      case SO_BROADCAST:
        v = 1;
        break;
      default:
        return prv_fail(-ENOPROTOOPT);
    }
  } else if (level == IPPROTO_TCP) {
    if (type != PBL_NET_STREAM) {
      return prv_fail(-EOPNOTSUPP);
    }

    switch (name) {
      case TCP_NODELAY:
        v = bsd.nodelay ? 1 : 0;
        break;
      case TCP_KEEPIDLE:
        v = ka.idle_s;
        break;
      case TCP_KEEPINTVL:
        v = ka.interval_s;
        break;
      case TCP_KEEPCNT:
        v = ka.count;
        break;
      default:
        return prv_fail(-ENOPROTOOPT);
    }
  } else if (level == IPPROTO_IPV6 && name == IPV6_V6ONLY) {
    v = 1;
  } else {
    return prv_fail(-ENOPROTOOPT);
  }

  return prv_ret(prv_get_value(val, len, &v, sizeof(v)));
}

// The interface that has IPv4 address @p addr: its index, or -EADDRNOTAVAIL
static int prv_if_by_addr(const struct in_addr *addr) {
  int ret = -EADDRNOTAVAIL;

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  PBL_NET__IF_FOREACH(nif) {
    if (nif->ipv4_set && memcmp(nif->ipv4_addr.b, addr, sizeof(nif->ipv4_addr.b)) == 0) {
      ret = nif->index;
      break;
    }
  }

  pbl_net__unlock();

  return ret;
}

// The interface named @p name: its index, or -ENODEV
static int prv_if_by_name(const char *name) {
  int ret = -ENODEV;

  if (!pbl_net__lock()) {
    return -EBADF;
  }

  PBL_NET__IF_FOREACH(nif) {
    if (strcmp(nif->name, name) == 0) {
      ret = nif->index;
      break;
    }
  }

  pbl_net__unlock();

  return ret;
}

static int prv_membership(int s, int level, int name, const void *val, socklen_t len) {
  struct pbl_net_sockaddr group;
  bool join;

  if (level == IPPROTO_IP) {
    struct ip_mreq mreq;

    if (len < sizeof(mreq)) {
      return -EINVAL;
    }
    memcpy(&mreq, val, sizeof(mreq));
    group = (struct pbl_net_sockaddr){.family = PBL_NET_IPV4};
    memcpy(group.ipv4.b, &mreq.imr_multiaddr, sizeof(group.ipv4.b));
    if (mreq.imr_interface.s_addr != htonl(INADDR_ANY)) {
      int ifindex = prv_if_by_addr(&mreq.imr_interface);

      if (ifindex < 0) {
        return ifindex;
      }
      group.scope = (uint8_t)ifindex;
    }
    join = name == IP_ADD_MEMBERSHIP;
  } else {
    struct ipv6_mreq mreq;

    if (len < sizeof(mreq)) {
      return -EINVAL;
    }
    memcpy(&mreq, val, sizeof(mreq));
    if (mreq.ipv6mr_interface > UINT8_MAX) {
      return -ENODEV;
    }
    group =
        (struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .scope = (uint8_t)mreq.ipv6mr_interface};
    memcpy(group.ipv6.b, &mreq.ipv6mr_multiaddr, sizeof(group.ipv6.b));
    join = name == IPV6_JOIN_GROUP;
  }

  return join ? pbl_net_join(s, &group) : pbl_net_leave(s, &group);
}

static int prv_bind_to_device(int s, const void *val, socklen_t len) {
  char name[PBL_NET_IF_NAME_LEN];
  int ifindex = 0;

  if (len >= sizeof(name)) {
    return -ENODEV;
  }
  memcpy(name, val, len);
  name[len] = '\0';

  if (name[0] != '\0') {
    ifindex = prv_if_by_name(name);
    if (ifindex < 0) {
      return ifindex;
    }
  }

  return pbl_net_bind_to_if(s, ifindex);
}

static int prv_set_keepalive(int s, const struct pbl_net__bsd_sock *bsd) {
  struct pbl_net_keepalive ka = prv_keepalive(bsd);
  int ret = pbl_net_set_keepalive(s, bsd->keepalive ? &ka : nullptr);

  return ret != 0 ? ret : prv_set(s, bsd);
}

int pbl_net_bsd_setsockopt(int s, int level, int name, const void *val, socklen_t len) {
  struct pbl_net__bsd_sock bsd;
  struct timeval tv;
  uint8_t type;
  int ret = prv_get(s, &bsd, &type);
  int v = 0;

  if (ret != 0) {
    return prv_fail(ret);
  }

  if (val == nullptr) {
    return prv_fail(-EINVAL);
  }

  if ((level == IPPROTO_IP && (name == IP_ADD_MEMBERSHIP || name == IP_DROP_MEMBERSHIP)) ||
      (level == IPPROTO_IPV6 && (name == IPV6_JOIN_GROUP || name == IPV6_LEAVE_GROUP))) {
    return prv_ret(prv_membership(s, level, name, val, len));
  }

  if (level == SOL_SOCKET && name == SO_BINDTODEVICE) {
    return prv_ret(prv_bind_to_device(s, val, len));
  }

  if (level == SOL_SOCKET && (name == SO_RCVTIMEO || name == SO_SNDTIMEO)) {
    if (len < sizeof(tv)) {
      return prv_fail(-EINVAL);
    }
    memcpy(&tv, val, sizeof(tv));
    ret = prv_timeval_to_ms(&tv, name == SO_RCVTIMEO ? &bsd.rcv_ms : &bsd.snd_ms);

    return prv_ret(ret != 0 ? ret : prv_set(s, &bsd));
  }

  if (len < sizeof(v)) {
    return prv_fail(-EINVAL);
  }
  memcpy(&v, val, sizeof(v));

  if (level == SOL_SOCKET) {
    switch (name) {
      case SO_KEEPALIVE:
        bsd.keepalive = v != 0;
        return prv_ret(prv_set_keepalive(s, &bsd));
      case SO_REUSEADDR:
      case SO_BROADCAST:
        return 0;
      default:
        return prv_fail(-ENOPROTOOPT);
    }
  }

  if (level == IPPROTO_TCP) {
    if (type != PBL_NET_STREAM) {
      return prv_fail(-EOPNOTSUPP);
    }

    switch (name) {
      case TCP_NODELAY:
        bsd.nodelay = v != 0;
        ret = pbl_net_set_nodelay(s, bsd.nodelay);
        return prv_ret(ret != 0 ? ret : prv_set(s, &bsd));
      case TCP_KEEPIDLE:
      case TCP_KEEPINTVL:
        if (v < 1 || v > UINT16_MAX) {
          return prv_fail(-EINVAL);
        }
        if (name == TCP_KEEPIDLE) {
          bsd.ka.idle_s = (uint16_t)v;
        } else {
          bsd.ka.interval_s = (uint16_t)v;
        }
        break;
      case TCP_KEEPCNT:
        if (v < 1 || v > UINT8_MAX) {
          return prv_fail(-EINVAL);
        }
        bsd.ka.count = (uint8_t)v;
        break;
      default:
        return prv_fail(-ENOPROTOOPT);
    }

    return prv_ret(bsd.keepalive ? prv_set_keepalive(s, &bsd) : prv_set(s, &bsd));
  }

  if (level == IPPROTO_IPV6 && name == IPV6_V6ONLY) {
    return v != 0 ? 0 : prv_fail(-EINVAL);
  }

  return prv_fail(-ENOPROTOOPT);
}

int pbl_net_bsd_fcntl(int s, int cmd, ...) {
  struct pbl_net__bsd_sock bsd;
  uint8_t type;
  int ret = prv_get(s, &bsd, &type);
  va_list args;

  if (ret != 0) {
    return prv_fail(ret);
  }

  if (cmd == F_GETFL) {
    return O_RDWR | (bsd.nonblock ? O_NONBLOCK : 0);
  }

  if (cmd != F_SETFL) {
    return prv_fail(-EINVAL);
  }

  va_start(args, cmd);
  bsd.nonblock = (va_arg(args, int) & O_NONBLOCK) != 0;
  va_end(args);

  return prv_ret(prv_set(s, &bsd));
}

static short prv_revents(uint8_t revents) {
  return (short)(((revents & PBL_NET_POLLIN) != 0U ? POLLIN : 0) |
                 ((revents & PBL_NET_POLLOUT) != 0U ? POLLOUT : 0) |
                 ((revents & PBL_NET_POLLERR) != 0U ? POLLERR : 0) |
                 ((revents & PBL_NET_POLLHUP) != 0U ? POLLHUP : 0) |
                 ((revents & PBL_NET_POLLNVAL) != 0U ? POLLNVAL : 0));
}

int pbl_net_bsd_poll(struct pollfd *fds, nfds_t n, int timeout_ms) {
  struct pbl_net_pollfd pfds[CONFIG_NET_SOCKETS];
  int ret;

  if (n > PBL_ARRAY_SIZE(pfds) || (fds == nullptr && n != 0U)) {
    return prv_fail(-EINVAL);
  }

  for (nfds_t i = 0U; i < n; i++) {
    pfds[i] = (struct pbl_net_pollfd){
      .fd = fds[i].fd,
      .events = (uint8_t)(((fds[i].events & POLLIN) != 0 ? PBL_NET_POLLIN : 0U) |
                          ((fds[i].events & POLLOUT) != 0 ? PBL_NET_POLLOUT : 0U)),
    };
  }

  ret = pbl_net_poll(pfds, n, timeout_ms < 0 ? PBL_FOREVER : PBL_MSEC((uint32_t)timeout_ms));
  if (ret < 0) {
    return prv_fail(ret);
  }

  for (nfds_t i = 0U; i < n; i++) {
    fds[i].revents = prv_revents(pfds[i].revents);
  }

  return ret;
}

int pbl_net_bsd_select(int n, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
                       struct timeval *timeout) {
  struct pbl_net_pollfd pfds[CONFIG_NET_SOCKETS];
  pbl_timeout_t wait = PBL_FOREVER;
  size_t count = 0U;
  uint32_t ms;
  int ready = 0;
  int ret;

  if (n < 0 || n > FD_SETSIZE) {
    return prv_fail(-EINVAL);
  }

  if (timeout != nullptr) {
    ret = prv_timeval_to_ms(timeout, &ms);
    if (ret != 0) {
      return prv_fail(-EINVAL);
    }
    wait = PBL_MSEC(ms);
  }

  for (int fd = 0; fd < n; fd++) {
    bool rd = readfds != nullptr && FD_ISSET(fd, readfds);
    bool wr = writefds != nullptr && FD_ISSET(fd, writefds);

    if (!rd && !wr) {
      continue;
    }
    if (count == PBL_ARRAY_SIZE(pfds)) {
      return prv_fail(-EBADF);
    }
    pfds[count++] = (struct pbl_net_pollfd){
      .fd = fd,
      .events = (uint8_t)((rd ? PBL_NET_POLLIN : 0U) | (wr ? PBL_NET_POLLOUT : 0U)),
    };
  }

  ret = pbl_net_poll(pfds, count, wait);
  if (ret < 0) {
    return prv_fail(ret);
  }

  for (size_t i = 0U; i < count; i++) {
    if ((pfds[i].revents & PBL_NET_POLLNVAL) != 0U) {
      return prv_fail(-EBADF);
    }
  }

  if (readfds != nullptr) {
    FD_ZERO(readfds);
  }
  if (writefds != nullptr) {
    FD_ZERO(writefds);
  }
  if (exceptfds != nullptr) {
    FD_ZERO(exceptfds);
  }

  // A connection that failed or is over is ready for both, to be told so
  for (size_t i = 0U; i < count; i++) {
    uint8_t over = pfds[i].revents & (PBL_NET_POLLERR | PBL_NET_POLLHUP);

    if ((pfds[i].events & PBL_NET_POLLIN) != 0U &&
        ((pfds[i].revents & PBL_NET_POLLIN) != 0U || over != 0U)) {
      FD_SET(pfds[i].fd, readfds);
      ready++;
    }
    if ((pfds[i].events & PBL_NET_POLLOUT) != 0U &&
        ((pfds[i].revents & PBL_NET_POLLOUT) != 0U || over != 0U)) {
      FD_SET(pfds[i].fd, writefds);
      ready++;
    }
  }

  return ready;
}

int pbl_net_bsd_inet_pton(int af, const char *src, void *dst) {
  if (af == AF_INET) {
    struct pbl_net_ipv4_addr a;

    if (pbl_net_ipv4_from_str(src, &a) != 0) {
      return 0;
    }
    memcpy(dst, a.b, sizeof(a.b));

    return 1;
  }

  if (af == AF_INET6) {
    struct pbl_net_ipv6_addr a;

    if (pbl_net_ipv6_from_str(src, &a) != 0) {
      return 0;
    }
    memcpy(dst, a.b, sizeof(a.b));

    return 1;
  }

  return prv_fail(-EAFNOSUPPORT);
}

const char *pbl_net_bsd_inet_ntop(int af, const void *src, char *dst, socklen_t size) {
  char buf[PBL_NET_IPV6_STR_LEN];

  if (af == AF_INET) {
    struct pbl_net_ipv4_addr a;

    memcpy(a.b, src, sizeof(a.b));
    pbl_net_ipv4_to_str(&a, buf);
  } else if (af == AF_INET6) {
    struct pbl_net_ipv6_addr a;

    memcpy(a.b, src, sizeof(a.b));
    pbl_net_ipv6_to_str(&a, buf);
  } else {
    errno = EAFNOSUPPORT;
    return nullptr;
  }

  if (strlen(buf) >= size) {
    errno = ENOSPC;
    return nullptr;
  }

  strcpy(dst, buf);

  return dst;
}

// The port @p service is: -EAI_SERVICE for text that is not one
static int prv_port(const char *service) {
  char *end;
  unsigned long port;

  if (service == nullptr) {
    return 0;
  }

  port = strtoul(service, &end, 10);
  if (end == service || *end != '\0' || port > UINT16_MAX) {
    return -EAI_SERVICE;
  }

  return (int)port;
}

static int prv_resolve_error(int err) {
  switch (err) {
    case -ENOENT:
    case -EINVAL:
      return EAI_NONAME;
    case -ETIMEDOUT:
    case -ENETUNREACH:
    case -ENETDOWN:
      return EAI_AGAIN;
    case -EAGAIN:
      return EAI_FAIL;
    default:
      errno = -err;
      return EAI_SYSTEM;
  }
}

// The addresses of @p family that @p host has, in @p addrs: how many, or a negative EAI_ error
static int prv_host(const char *host, enum pbl_net_family family, int flags,
                    struct pbl_net_sockaddr *addrs) {
  int ret;

  addrs[0] = (struct pbl_net_sockaddr){.family = (uint8_t)family};

  if (host == nullptr) {
    if ((flags & AI_PASSIVE) == 0) {
      if (family == PBL_NET_IPV4) {
        addrs[0].ipv4 = (struct pbl_net_ipv4_addr){{127, 0, 0, 1}};
      } else {
        addrs[0].ipv6.b[15] = 1U;
      }
    }

    return 1;
  }

  if (family == PBL_NET_IPV4 ? pbl_net_ipv4_from_str(host, &addrs[0].ipv4) == 0
                             : pbl_net_ipv6_from_str(host, &addrs[0].ipv6) == 0) {
    return 1;
  }

  if ((flags & AI_NUMERICHOST) != 0) {
    return -EAI_NONAME;
  }

  ret = pbl_net_resolve(host, family, addrs, AI_ADDRS, PBL_MSEC(CONFIG_NET_BSD_RESOLVE_TIMEOUT_MS));

  return ret >= 0 ? ret : -prv_resolve_error(ret);
}

// A numeric host is of one family only
static bool prv_is_addr(const char *host, enum pbl_net_family family) {
  struct pbl_net_ipv4_addr a4;
  struct pbl_net_ipv6_addr a6;

  if (host == nullptr) {
    return false;
  }

  return family == PBL_NET_IPV4 ? pbl_net_ipv4_from_str(host, &a4) == 0
                                : pbl_net_ipv6_from_str(host, &a6) == 0;
}

struct prv_ai {
  struct addrinfo ai;
  struct sockaddr_storage addr;
};

int pbl_net_bsd_getaddrinfo(const char *host, const char *service, const struct addrinfo *hints,
                            struct addrinfo **res) {
  static const int socktypes[] = {SOCK_STREAM, SOCK_DGRAM};
  struct pbl_net_sockaddr addrs[2U * AI_ADDRS];
  int flags = hints != nullptr ? hints->ai_flags : 0;
  int want_family = hints != nullptr ? hints->ai_family : AF_UNSPEC;
  int want_type = hints != nullptr ? hints->ai_socktype : 0;
  int want_proto = hints != nullptr ? hints->ai_protocol : 0;
  size_t num = 0U;
  size_t types = 0U;
  struct prv_ai *list;
  int err = EAI_NONAME;
  int port;

  if (host == nullptr && service == nullptr) {
    return EAI_NONAME;
  }
  if ((flags & ~(AI_PASSIVE | AI_NUMERICHOST | AI_ADDRCONFIG | AI_NUMERICSERV)) != 0) {
    return EAI_BADFLAGS;
  }
  if (want_family != AF_UNSPEC && want_family != AF_INET && want_family != AF_INET6) {
    return EAI_FAMILY;
  }
  if (want_type != 0 && want_type != SOCK_STREAM && want_type != SOCK_DGRAM) {
    return EAI_SOCKTYPE;
  }

  port = prv_port(service);
  if (port < 0) {
    return -port;
  }

  for (enum pbl_net_family family = PBL_NET_IPV4; family <= PBL_NET_IPV6; family++) {
    enum pbl_net_family other = family == PBL_NET_IPV4 ? PBL_NET_IPV6 : PBL_NET_IPV4;
    int ret;

    if ((want_family == AF_INET && family != PBL_NET_IPV4) ||
        (want_family == AF_INET6 && family != PBL_NET_IPV6) || prv_is_addr(host, other)) {
      continue;
    }

    ret = prv_host(host, family, flags, &addrs[num]);
    if (ret < 0) {
      err = -ret;
    } else {
      num += (size_t)ret;
    }
  }

  if (num == 0U) {
    return err;
  }

  for (size_t t = 0U; t < PBL_ARRAY_SIZE(socktypes); t++) {
    int proto = socktypes[t] == SOCK_STREAM ? IPPROTO_TCP : IPPROTO_UDP;

    if ((want_type == 0 || want_type == socktypes[t]) && (want_proto == 0 || want_proto == proto)) {
      types++;
    }
  }
  if (types == 0U) {
    return EAI_SOCKTYPE;
  }

  list = pbl_calloc(num * types, sizeof(*list));
  if (list == nullptr) {
    return EAI_MEMORY;
  }

  for (size_t i = 0U, at = 0U; i < num; i++) {
    for (size_t t = 0U; t < PBL_ARRAY_SIZE(socktypes); t++) {
      int proto = socktypes[t] == SOCK_STREAM ? IPPROTO_TCP : IPPROTO_UDP;
      struct prv_ai *e = &list[at];

      if ((want_type != 0 && want_type != socktypes[t]) ||
          (want_proto != 0 && want_proto != proto)) {
        continue;
      }

      addrs[i].port = (uint16_t)port;
      e->ai = (struct addrinfo){
        .ai_flags = flags,
        .ai_family = addrs[i].family == PBL_NET_IPV4 ? AF_INET : AF_INET6,
        .ai_socktype = socktypes[t],
        .ai_protocol = proto,
        .ai_addrlen = prv_from_addr(&addrs[i], &e->addr),
        .ai_addr = (struct sockaddr *)&e->addr,
        .ai_next = ++at < num * types ? &list[at].ai : nullptr,
      };
    }
  }

  *res = &list[0].ai;

  return 0;
}

void pbl_net_bsd_freeaddrinfo(struct addrinfo *res) {
  pbl_free(res);
}

const char *pbl_net_bsd_gai_strerror(int err) {
  switch (err) {
    case EAI_AGAIN:
      return "Temporary failure in name resolution";
    case EAI_BADFLAGS:
      return "Bad flags";
    case EAI_FAIL:
      return "Name resolution failed";
    case EAI_FAMILY:
      return "Family not supported";
    case EAI_MEMORY:
      return "Out of memory";
    case EAI_NONAME:
      return "Name or service not known";
    case EAI_SERVICE:
      return "Service not supported";
    case EAI_SOCKTYPE:
      return "Socket type not supported";
    case EAI_SYSTEM:
      return "System error";
    default:
      return "Unknown error";
  }
}
