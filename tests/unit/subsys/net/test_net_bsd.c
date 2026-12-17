/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_test.h"
#include "random.h"

#include <pbl/net/bsd.h>

// The BSD API over the loopback interface, with calls that do not wait: no thread runs here

static const struct pbl_net_ipv4_addr s_our_ip = {{192, 168, 1, 10}};

static struct pbl_net__if *s_lo;
static int s_kicks;

int pbl_msgq_put(struct pbl_msgq *q, const void *msg, pbl_timeout_t timeout) {
  return 0;
}

void pbl_net__lo_kick(void) {
  s_kicks++;
}

// The network thread, until nothing waits on the loopback interface
static void prv_run(void) {
  while (s_kicks != 0) {
    s_kicks = 0;
    pbl_net__lo_poll(s_lo);
    (void)pbl_net__tcp_tick();
  }
}

static struct sockaddr_in prv_addr4(uint32_t addr, uint16_t port) {
  return (struct sockaddr_in){
    .sin_family = AF_INET,
    .sin_port = htons(port),
    .sin_addr = {htonl(addr)},
  };
}

static int prv_nonblocking(int domain, int type) {
  int s = socket(domain, type, 0);

  pbl_test_assert(s >= 0);
  pbl_test_assert_eq(fcntl(s, F_SETFL, O_NONBLOCK), 0);

  return s;
}

// A listening socket on port 80, a socket connected to it and the socket of that connection
static void prv_connected(int *l, int *c, int *s) {
  struct sockaddr_in addr = prv_addr4(INADDR_ANY, 80U);
  struct sockaddr_in to = prv_addr4(INADDR_LOOPBACK, 80U);

  *l = prv_nonblocking(AF_INET, SOCK_STREAM);
  *c = prv_nonblocking(AF_INET, SOCK_STREAM);
  pbl_test_assert_eq(bind(*l, (struct sockaddr *)&addr, sizeof(addr)), 0);
  pbl_test_assert_eq(listen(*l, 1), 0);
  pbl_test_assert_eq(connect(*c, (struct sockaddr *)&to, sizeof(to)), -1);
  pbl_test_assert_eq(errno, EINPROGRESS);
  prv_run();
  *s = accept(*l, nullptr, nullptr);
  pbl_test_assert(*s >= 0);
}

PBL_TEST_SETUP(net_bsd) {
  net_test_setup();
  s_lo = pbl_net__lo_add();
  pbl_test_assert(s_lo != nullptr);
  s_kicks = 0;
  pbl_net__icmpv4_reset();
  pbl_net__icmpv6_reset();
  pbl_net__udp_reset();
  pbl_net__tcp_reset();
  pbl_net__sock_reset();
  pbl_test_assert_eq(pbl_net__random_init(), 0);
  pbl_net__ipv4_set_addr(&s_nif, &s_our_ip, &(struct pbl_net_ipv4_addr){{255, 255, 255, 0}},
                         nullptr);
  s_num_tx = 0;
  errno = 0;
}

PBL_TEST_TEARDOWN(net_bsd) {
  prv_run();
  pbl_net__arp_reset(&s_nif);
  pbl_net__nd_reset(&s_nif);
  net_test_assert_no_leak();
}

PBL_TEST(net_bsd, sockets) {
  int s;

  pbl_test_assert_eq(socket(AF_UNSPEC, SOCK_DGRAM, 0), -1);
  pbl_test_assert_eq(errno, EAFNOSUPPORT);
  pbl_test_assert_eq(socket(AF_INET, 9, 0), -1);
  pbl_test_assert_eq(errno, EPROTONOSUPPORT);
  pbl_test_assert_eq(socket(AF_INET, SOCK_DGRAM, IPPROTO_TCP), -1);
  pbl_test_assert_eq(errno, EPROTONOSUPPORT);

  s = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
  pbl_test_assert(s >= 0);
  pbl_test_assert_eq(close(s), 0);
  pbl_test_assert_eq(close(s), -1);
  pbl_test_assert_eq(errno, EBADF);

  s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  pbl_test_assert(s >= 0);
  // The sockets of the other API, by the same descriptors
  pbl_test_assert_eq(pbl_net_close(s), 0);
}

PBL_TEST(net_bsd, addresses) {
  struct sockaddr_in addr = prv_addr4(INADDR_LOOPBACK, 7U);
  struct sockaddr_in6 addr6 = {.sin6_family = AF_INET6, .sin6_port = htons(7U)};
  struct sockaddr_storage ss;
  socklen_t len;
  int s = socket(AF_INET, SOCK_DGRAM, 0);

  pbl_test_assert_eq(bind(s, nullptr, 0), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(bind(s, (struct sockaddr *)&addr, sizeof(addr) - 1U), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(bind(s, (struct sockaddr *)&addr6, sizeof(addr6)), -1);
  pbl_test_assert_eq(errno, EAFNOSUPPORT);
  ss = (struct sockaddr_storage){.ss_family = AF_UNSPEC};
  pbl_test_assert_eq(bind(s, (struct sockaddr *)&ss, sizeof(ss)), -1);
  pbl_test_assert_eq(errno, EAFNOSUPPORT);
  pbl_test_assert_eq(bind(9, (struct sockaddr *)&addr, sizeof(addr)), -1);
  pbl_test_assert_eq(errno, EBADF);
  pbl_test_assert_eq(bind(s, (struct sockaddr *)&addr, sizeof(struct sockaddr)), 0);

  len = sizeof(ss);
  pbl_test_assert_eq(getsockname(s, (struct sockaddr *)&ss, &len), 0);
  pbl_test_assert_eq(len, sizeof(addr));
  pbl_test_assert_mem_eq(&ss, &addr, sizeof(addr));

  // Cut to the room there is, the whole length told
  memset(&ss, 0xAA, sizeof(ss));
  len = 4U;
  pbl_test_assert_eq(getsockname(s, (struct sockaddr *)&ss, &len), 0);
  pbl_test_assert_eq(len, sizeof(addr));
  pbl_test_assert_mem_eq(&ss, &addr, 4U);
  pbl_test_assert_eq(((const uint8_t *)&ss)[4], 0xAAU);

  len = sizeof(ss);
  pbl_test_assert_eq(getpeername(s, (struct sockaddr *)&ss, &len), -1);
  pbl_test_assert_eq(errno, ENOTCONN);
  addr = prv_addr4(INADDR_LOOPBACK, 9U);
  pbl_test_assert_eq(connect(s, (struct sockaddr *)&addr, sizeof(addr)), 0);
  pbl_test_assert_eq(getpeername(s, (struct sockaddr *)&ss, &len), 0);
  pbl_test_assert_mem_eq(&ss, &addr, sizeof(addr));
  pbl_test_assert_eq(getsockname(9, (struct sockaddr *)&ss, &len), -1);
  pbl_test_assert_eq(errno, EBADF);
}

PBL_TEST(net_bsd, datagrams) {
  struct sockaddr_in addr = prv_addr4(INADDR_ANY, 7U);
  struct sockaddr_in to = prv_addr4(INADDR_LOOPBACK, 7U);
  struct sockaddr_in from;
  socklen_t len = sizeof(from);
  int server = socket(AF_INET, SOCK_DGRAM, 0);
  int client = socket(AF_INET, SOCK_DGRAM, 0);
  uint8_t buf[16];

  pbl_test_assert_eq(bind(server, (struct sockaddr *)&addr, sizeof(addr)), 0);
  pbl_test_assert_eq(recv(server, buf, sizeof(buf), MSG_DONTWAIT), -1);
  pbl_test_assert_eq(errno, EAGAIN);
  pbl_test_assert_eq(send(client, "ping", 4U, 0), -1);
  pbl_test_assert_eq(errno, ENOTCONN);
  pbl_test_assert_eq(sendto(client, "ping", 4U, 0x1000, (struct sockaddr *)&to, sizeof(to)), -1);
  pbl_test_assert_eq(errno, EOPNOTSUPP);
  pbl_test_assert_eq(sendto(client, "ping", 4U, MSG_NOSIGNAL, (struct sockaddr *)&to, 2U), -1);
  pbl_test_assert_eq(errno, EINVAL);

  pbl_test_assert_eq(sendto(client, "ping", 4U, MSG_NOSIGNAL, (struct sockaddr *)&to, sizeof(to)),
                     4);
  prv_run();
  pbl_test_assert_eq(recvfrom(server, buf, sizeof(buf), 0x1000, nullptr, nullptr), -1);
  pbl_test_assert_eq(errno, EOPNOTSUPP);
  pbl_test_assert_eq(
      recvfrom(server, buf, sizeof(buf), MSG_DONTWAIT, (struct sockaddr *)&from, &len), 4);
  pbl_test_assert_mem_eq(buf, "ping", 4U);
  pbl_test_assert_eq(len, sizeof(from));
  pbl_test_assert_eq(from.sin_family, AF_INET);
  pbl_test_assert_eq(from.sin_addr.s_addr, htonl(INADDR_LOOPBACK));

  // To the peer of a connected socket
  pbl_test_assert_eq(connect(server, (struct sockaddr *)&from, len), 0);
  pbl_test_assert_eq(send(server, "pong!", 5U, 0), 5);
  prv_run();

  // A datagram larger than the room is cut to it, and the next one is whole
  pbl_test_assert_eq(sendto(server, "next", 4U, 0, nullptr, 0), 4);
  prv_run();
  pbl_test_assert_eq(recv(client, buf, 3U, MSG_DONTWAIT), 3);
  pbl_test_assert_mem_eq(buf, "pon", 3U);
  pbl_test_assert_eq(recv(client, buf, sizeof(buf), MSG_DONTWAIT), 4);
  pbl_test_assert_mem_eq(buf, "next", 4U);

  pbl_test_assert_eq(close(server), 0);
  pbl_test_assert_eq(close(client), 0);
}

PBL_TEST(net_bsd, datagrams_ipv6) {
  struct sockaddr_in6 addr = {.sin6_family = AF_INET6, .sin6_port = htons(7U)};
  struct sockaddr_in6 to = {
    .sin6_family = AF_INET6,
    .sin6_port = htons(7U),
    .sin6_addr = IN6ADDR_LOOPBACK_INIT
  };
  struct sockaddr_in6 from;
  socklen_t len = sizeof(from);
  int server = prv_nonblocking(AF_INET6, SOCK_DGRAM);
  int client = prv_nonblocking(AF_INET6, SOCK_DGRAM);
  uint8_t buf[16];

  pbl_test_assert(IN6_IS_ADDR_LOOPBACK(&to.sin6_addr));
  pbl_test_assert(IN6_IS_ADDR_UNSPECIFIED(&in6addr_any));
  pbl_test_assert(!IN6_IS_ADDR_MULTICAST(&in6addr_loopback));

  pbl_test_assert_eq(bind(server, (struct sockaddr *)&addr, sizeof(addr)), 0);
  to.sin6_scope_id = 256U;
  pbl_test_assert_eq(sendto(client, "ping", 4U, 0, (struct sockaddr *)&to, sizeof(to)), -1);
  pbl_test_assert_eq(errno, EINVAL);
  to.sin6_scope_id = 0U;
  pbl_test_assert_eq(sendto(client, "ping", 4U, 0, (struct sockaddr *)&to, sizeof(to)), 4);
  prv_run();
  pbl_test_assert_eq(recvfrom(server, buf, sizeof(buf), 0, (struct sockaddr *)&from, &len), 4);
  pbl_test_assert_eq(len, sizeof(from));
  pbl_test_assert_eq(from.sin6_family, AF_INET6);
  pbl_test_assert_mem_eq(&from.sin6_addr, &in6addr_loopback, sizeof(from.sin6_addr));
  // The interface it came on
  pbl_test_assert_eq(from.sin6_scope_id, s_lo->index);
}

PBL_TEST(net_bsd, stream) {
  struct sockaddr_in peer = prv_addr4(INADDR_LOOPBACK, 80U);
  struct sockaddr_in local;
  socklen_t len;
  struct pollfd pfd;
  uint8_t buf[16];
  int l, c, s, err;

  prv_connected(&l, &c, &s);

  // Ready to send once connected, without an error
  pfd = (struct pollfd){.fd = c, .events = POLLIN | POLLOUT};
  pbl_test_assert_eq(poll(&pfd, 1U, 0), 1);
  pbl_test_assert_eq(pfd.revents, POLLOUT);
  len = sizeof(err);
  pbl_test_assert_eq(getsockopt(c, SOL_SOCKET, SO_ERROR, &err, &len), 0);
  pbl_test_assert_eq(err, 0);
  pbl_test_assert_eq(connect(c, (struct sockaddr *)&peer, sizeof(peer)), -1);
  pbl_test_assert_eq(errno, EISCONN);

  len = sizeof(local);
  pbl_test_assert_eq(getsockname(c, (struct sockaddr *)&local, &len), 0);
  len = sizeof(peer);
  pbl_test_assert_eq(getpeername(s, (struct sockaddr *)&peer, &len), 0);
  pbl_test_assert_mem_eq(&peer, &local, sizeof(peer));

  // The socket of a connection waits in its calls, whatever its listener does
  pbl_test_assert_eq(fcntl(l, F_GETFL) & O_NONBLOCK, O_NONBLOCK);
  pbl_test_assert_eq(fcntl(s, F_GETFL) & O_NONBLOCK, 0);
  pbl_test_assert_eq(accept(l, nullptr, nullptr), -1);
  pbl_test_assert_eq(errno, EAGAIN);

  pbl_test_assert_eq(send(c, "request", 7U, 0), 7);
  prv_run();
  len = sizeof(peer);
  pbl_test_assert_eq(recvfrom(s, buf, sizeof(buf), MSG_DONTWAIT, (struct sockaddr *)&peer, &len),
                     7);
  pbl_test_assert_mem_eq(buf, "request", 7U);
  pbl_test_assert_mem_eq(&peer, &local, sizeof(peer));
  // The address given is not used
  pbl_test_assert_eq(
      sendto(s, "answer", 6U, MSG_DONTWAIT, (struct sockaddr *)&local, sizeof(local)), 6);
  prv_run();
  pbl_test_assert_eq(recv(c, buf, sizeof(buf), 0), 6);
  pbl_test_assert_mem_eq(buf, "answer", 6U);
  pbl_test_assert_eq(recv(c, buf, sizeof(buf), 0), -1);
  pbl_test_assert_eq(errno, EAGAIN);

  pbl_test_assert_eq(shutdown(c, 9), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(shutdown(c, SHUT_RD), 0);
  pbl_test_assert_eq(shutdown(9, SHUT_RD), -1);
  pbl_test_assert_eq(errno, EBADF);
  pbl_test_assert_eq(shutdown(c, SHUT_WR), 0);
  prv_run();
  pbl_test_assert_eq(send(c, "more", 4U, 0), -1);
  pbl_test_assert_eq(errno, EPIPE);
  pbl_test_assert_eq(recv(s, buf, sizeof(buf), MSG_DONTWAIT), 0);
  pfd = (struct pollfd){.fd = s, .events = POLLIN};
  pbl_test_assert_eq(poll(&pfd, 1U, 0), 1);
  pbl_test_assert((pfd.revents & POLLIN) != 0);

  pbl_test_assert_eq(close(s), 0);
  pbl_test_assert_eq(close(c), 0);
  pbl_test_assert_eq(close(l), 0);
}

PBL_TEST(net_bsd, stream_refused) {
  struct sockaddr_in to = prv_addr4(INADDR_LOOPBACK, 81U);
  struct timeval tv = {0};
  fd_set rd, wr, ex;
  socklen_t len;
  int c = prv_nonblocking(AF_INET, SOCK_STREAM);
  int err;

  pbl_test_assert_eq(connect(c, (struct sockaddr *)&to, sizeof(to)), -1);
  pbl_test_assert_eq(errno, EINPROGRESS);

  FD_ZERO(&wr);
  FD_SET(c, &wr);
  pbl_test_assert_eq(select(c + 1, nullptr, &wr, nullptr, &tv), 0);
  pbl_test_assert(!FD_ISSET(c, &wr));
  len = sizeof(err);
  pbl_test_assert_eq(getsockopt(c, SOL_SOCKET, SO_ERROR, &err, &len), 0);
  pbl_test_assert_eq(err, 0);

  prv_run();

  // Ready for both, and the error tells how it went
  FD_ZERO(&rd);
  FD_ZERO(&wr);
  FD_ZERO(&ex);
  FD_SET(c, &rd);
  FD_SET(c, &wr);
  FD_SET(c, &ex);
  pbl_test_assert_eq(select(c + 1, &rd, &wr, &ex, &tv), 2);
  pbl_test_assert(FD_ISSET(c, &rd));
  pbl_test_assert(FD_ISSET(c, &wr));
  pbl_test_assert(!FD_ISSET(c, &ex));
  pbl_test_assert_eq(getsockopt(c, SOL_SOCKET, SO_ERROR, &err, &len), 0);
  pbl_test_assert_eq(err, ECONNREFUSED);
}

PBL_TEST(net_bsd, select) {
  struct sockaddr_in addr = prv_addr4(INADDR_LOOPBACK, 7U);
  struct timeval tv = {0};
  fd_set rd, wr;
  int a = socket(AF_INET, SOCK_DGRAM, 0);
  int b = socket(AF_INET, SOCK_DGRAM, 0);

  pbl_test_assert_eq(bind(a, (struct sockaddr *)&addr, sizeof(addr)), 0);

  // A datagram socket is always ready to send
  FD_ZERO(&rd);
  FD_ZERO(&wr);
  FD_SET(a, &rd);
  FD_SET(b, &rd);
  FD_SET(b, &wr);
  pbl_test_assert_eq(select(b + 1, &rd, &wr, nullptr, &tv), 1);
  pbl_test_assert(!FD_ISSET(a, &rd));
  pbl_test_assert(!FD_ISSET(b, &rd));
  pbl_test_assert(FD_ISSET(b, &wr));

  pbl_test_assert_eq(sendto(b, "x", 1U, 0, (struct sockaddr *)&addr, sizeof(addr)), 1);
  prv_run();
  FD_ZERO(&rd);
  FD_SET(a, &rd);
  FD_SET(b, &rd);
  pbl_test_assert_eq(select(b + 1, &rd, nullptr, nullptr, &tv), 1);
  pbl_test_assert(FD_ISSET(a, &rd));
  pbl_test_assert(!FD_ISSET(b, &rd));

  // Sockets past the count given are not looked at
  FD_ZERO(&rd);
  FD_SET(a, &rd);
  pbl_test_assert_eq(select(a, &rd, nullptr, nullptr, &tv), 0);

  FD_ZERO(&rd);
  FD_SET(b + 1, &rd);
  pbl_test_assert_eq(select(b + 2, &rd, nullptr, nullptr, &tv), -1);
  pbl_test_assert_eq(errno, EBADF);
  pbl_test_assert_eq(select(-1, nullptr, nullptr, nullptr, &tv), -1);
  pbl_test_assert_eq(errno, EINVAL);
  tv.tv_usec = 1000000;
  pbl_test_assert_eq(select(0, nullptr, nullptr, nullptr, &tv), -1);
  pbl_test_assert_eq(errno, EINVAL);
}

PBL_TEST(net_bsd, poll) {
  struct pollfd fds[CONFIG_NET_SOCKETS + 1] = {
    {.fd = socket(AF_INET, SOCK_DGRAM, 0), .events = POLLIN | POLLOUT},
    {.fd = -1, .events = POLLIN},
    {.fd = 3, .events = POLLIN},
  };

  pbl_test_assert_eq(poll(fds, 3U, 0), 2);
  pbl_test_assert_eq(fds[0].revents, POLLOUT);
  pbl_test_assert_eq(fds[1].revents, 0);
  pbl_test_assert_eq(fds[2].revents, POLLNVAL);

  pbl_test_assert_eq(poll(fds, CONFIG_NET_SOCKETS + 1U, 0), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(poll(nullptr, 1U, 0), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(poll(nullptr, 0U, 0), 0);
}

PBL_TEST(net_bsd, flags) {
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  uint8_t buf[4];

  pbl_test_assert_eq(fcntl(s, F_GETFL), O_RDWR);
  pbl_test_assert_eq(fcntl(s, F_SETFL, O_RDWR | O_NONBLOCK), 0);
  pbl_test_assert_eq(fcntl(s, F_GETFL), O_RDWR | O_NONBLOCK);
  pbl_test_assert_eq(recv(s, buf, sizeof(buf), 0), -1);
  pbl_test_assert_eq(errno, EAGAIN);
  pbl_test_assert_eq(fcntl(s, F_SETFL, 0), 0);
  pbl_test_assert_eq(fcntl(s, F_GETFL), O_RDWR);
  pbl_test_assert_eq(fcntl(s, F_GETFD), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(fcntl(9, F_GETFL), -1);
  pbl_test_assert_eq(errno, EBADF);

  // A socket opened in the place of one that did not wait does
  pbl_test_assert_eq(fcntl(s, F_SETFL, O_NONBLOCK), 0);
  pbl_test_assert_eq(close(s), 0);
  pbl_test_assert_eq(pbl_net_socket(PBL_NET_IPV4, PBL_NET_DGRAM), s);
  pbl_test_assert_eq(fcntl(s, F_GETFL), O_RDWR);
}

static int prv_get_int(int s, int level, int name) {
  socklen_t len = sizeof(int);
  int v = -1;

  pbl_test_assert_eq(getsockopt(s, level, name, &v, &len), 0);
  pbl_test_assert_eq(len, sizeof(int));

  return v;
}

static int prv_set_int(int s, int level, int name, int v) {
  return setsockopt(s, level, name, &v, sizeof(v));
}

PBL_TEST(net_bsd, options) {
  struct timeval tv = {.tv_sec = 2, .tv_usec = 1};
  socklen_t len = sizeof(tv);
  int d = socket(AF_INET6, SOCK_DGRAM, 0);
  int s = socket(AF_INET, SOCK_STREAM, 0);
  int v = 1;

  pbl_test_assert_eq(prv_get_int(d, SOL_SOCKET, SO_TYPE), SOCK_DGRAM);
  pbl_test_assert_eq(prv_get_int(s, SOL_SOCKET, SO_TYPE), SOCK_STREAM);
  pbl_test_assert_eq(prv_get_int(d, SOL_SOCKET, SO_PROTOCOL), IPPROTO_UDP);
  pbl_test_assert_eq(prv_get_int(s, SOL_SOCKET, SO_PROTOCOL), IPPROTO_TCP);
  pbl_test_assert_eq(prv_get_int(d, SOL_SOCKET, SO_DOMAIN), AF_INET6);
  pbl_test_assert_eq(prv_get_int(s, SOL_SOCKET, SO_DOMAIN), AF_INET);
  pbl_test_assert_eq(prv_get_int(s, SOL_SOCKET, SO_ERROR), 0);
  pbl_test_assert_eq(prv_get_int(d, SOL_SOCKET, SO_ERROR), 0);

  pbl_test_assert_eq(prv_set_int(s, SOL_SOCKET, SO_REUSEADDR, 1), 0);
  pbl_test_assert_eq(prv_get_int(s, SOL_SOCKET, SO_REUSEADDR), 1);
  pbl_test_assert_eq(prv_set_int(d, SOL_SOCKET, SO_BROADCAST, 1), 0);
  pbl_test_assert_eq(prv_get_int(d, SOL_SOCKET, SO_BROADCAST), 1);
  pbl_test_assert_eq(prv_get_int(d, IPPROTO_IPV6, IPV6_V6ONLY), 1);
  pbl_test_assert_eq(prv_set_int(d, IPPROTO_IPV6, IPV6_V6ONLY, 1), 0);
  pbl_test_assert_eq(prv_set_int(d, IPPROTO_IPV6, IPV6_V6ONLY, 0), -1);
  pbl_test_assert_eq(errno, EINVAL);

  // Times are rounded up to milliseconds
  pbl_test_assert_eq(setsockopt(d, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0);
  tv = (struct timeval){0};
  pbl_test_assert_eq(getsockopt(d, SOL_SOCKET, SO_RCVTIMEO, &tv, &len), 0);
  pbl_test_assert_eq(tv.tv_sec, 2);
  pbl_test_assert_eq(tv.tv_usec, 1000);
  pbl_test_assert_eq(getsockopt(d, SOL_SOCKET, SO_SNDTIMEO, &tv, &len), 0);
  pbl_test_assert_eq(tv.tv_sec, 0);
  pbl_test_assert_eq(tv.tv_usec, 0);
  tv = (struct timeval){.tv_sec = -1};
  pbl_test_assert_eq(setsockopt(d, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)), -1);
  pbl_test_assert_eq(errno, EDOM);
  pbl_test_assert_eq(setsockopt(d, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv) - 1U), -1);
  pbl_test_assert_eq(errno, EINVAL);

  pbl_test_assert_eq(setsockopt(d, SOL_SOCKET, SO_BINDTODEVICE, "lo", 2U), 0);
  pbl_test_assert_eq(pbl_net__socks[0].ifindex, s_lo->index);
  pbl_test_assert_eq(setsockopt(d, SOL_SOCKET, SO_BINDTODEVICE, "", 0U), 0);
  pbl_test_assert_eq(pbl_net__socks[0].ifindex, 0);
  pbl_test_assert_eq(setsockopt(d, SOL_SOCKET, SO_BINDTODEVICE, "nope", 4U), -1);
  pbl_test_assert_eq(errno, ENODEV);
  pbl_test_assert_eq(setsockopt(d, SOL_SOCKET, SO_BINDTODEVICE, "interface", 9U), -1);
  pbl_test_assert_eq(errno, ENODEV);

  pbl_test_assert_eq(prv_set_int(d, SOL_SOCKET, 999, 1), -1);
  pbl_test_assert_eq(errno, ENOPROTOOPT);
  pbl_test_assert_eq(prv_set_int(d, 999, SO_KEEPALIVE, 1), -1);
  pbl_test_assert_eq(errno, ENOPROTOOPT);
  pbl_test_assert_eq(prv_set_int(d, IPPROTO_TCP, TCP_NODELAY, 1), -1);
  pbl_test_assert_eq(errno, EOPNOTSUPP);
  pbl_test_assert_eq(prv_set_int(d, SOL_SOCKET, SO_KEEPALIVE, 1), -1);
  pbl_test_assert_eq(errno, EOPNOTSUPP);
  pbl_test_assert_eq(prv_set_int(9, SOL_SOCKET, SO_KEEPALIVE, 1), -1);
  pbl_test_assert_eq(errno, EBADF);
  pbl_test_assert_eq(setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, &v, sizeof(v) - 1U), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, nullptr, sizeof(v)), -1);
  pbl_test_assert_eq(errno, EINVAL);
  len = sizeof(v) - 1U;
  pbl_test_assert_eq(getsockopt(s, SOL_SOCKET, SO_TYPE, &v, &len), -1);
  pbl_test_assert_eq(errno, EINVAL);
  len = sizeof(v);
  pbl_test_assert_eq(getsockopt(s, SOL_SOCKET, SO_BINDTODEVICE, &v, &len), -1);
  pbl_test_assert_eq(errno, ENOPROTOOPT);
  pbl_test_assert_eq(getsockopt(d, IPPROTO_TCP, TCP_NODELAY, &v, &len), -1);
  pbl_test_assert_eq(errno, EOPNOTSUPP);
  pbl_test_assert_eq(getsockopt(9, SOL_SOCKET, SO_TYPE, &v, &len), -1);
  pbl_test_assert_eq(errno, EBADF);
}

PBL_TEST(net_bsd, stream_options) {
  const struct pbl_net__tcp_conn *conn = &pbl_net__tcp_conns[0];
  int l = socket(AF_INET, SOCK_STREAM, 0);
  int c, s;

  // As elsewhere at first
  pbl_test_assert_eq(prv_get_int(l, SOL_SOCKET, SO_KEEPALIVE), 0);
  pbl_test_assert_eq(prv_get_int(l, IPPROTO_TCP, TCP_KEEPIDLE), 7200);
  pbl_test_assert_eq(prv_get_int(l, IPPROTO_TCP, TCP_KEEPINTVL), 75);
  pbl_test_assert_eq(prv_get_int(l, IPPROTO_TCP, TCP_KEEPCNT), 9);
  pbl_test_assert_eq(prv_get_int(l, IPPROTO_TCP, TCP_NODELAY), 0);

  // The times are kept until keepalive is on, and taken at once from then on
  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_KEEPIDLE, 60), 0);
  pbl_test_assert_eq(conn->ka_idle_s, 0U);
  pbl_test_assert_eq(prv_set_int(l, SOL_SOCKET, SO_KEEPALIVE, 1), 0);
  pbl_test_assert_eq(conn->ka_idle_s, 60U);
  pbl_test_assert_eq(conn->ka_interval_s, 75U);
  pbl_test_assert_eq(conn->ka_count, 9U);
  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_KEEPINTVL, 5), 0);
  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_KEEPCNT, 3), 0);
  pbl_test_assert_eq(conn->ka_interval_s, 5U);
  pbl_test_assert_eq(conn->ka_count, 3U);
  pbl_test_assert_eq(prv_get_int(l, SOL_SOCKET, SO_KEEPALIVE), 1);
  pbl_test_assert_eq(prv_get_int(l, IPPROTO_TCP, TCP_KEEPIDLE), 60);
  pbl_test_assert_eq(prv_get_int(l, IPPROTO_TCP, TCP_KEEPINTVL), 5);
  pbl_test_assert_eq(prv_get_int(l, IPPROTO_TCP, TCP_KEEPCNT), 3);

  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_KEEPIDLE, 0), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_KEEPINTVL, 65536), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_KEEPCNT, 256), -1);
  pbl_test_assert_eq(errno, EINVAL);
  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, 999, 1), -1);
  pbl_test_assert_eq(errno, ENOPROTOOPT);

  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_NODELAY, 1), 0);
  pbl_test_assert(conn->nodelay);
  pbl_test_assert_eq(prv_get_int(l, IPPROTO_TCP, TCP_NODELAY), 1);
  pbl_test_assert_eq(close(l), 0);

  // The socket of a connection tells the options it has from its listener
  prv_connected(&l, &c, &s);
  pbl_test_assert_eq(prv_set_int(l, SOL_SOCKET, SO_KEEPALIVE, 1), 0);
  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_KEEPIDLE, 30), 0);
  pbl_test_assert_eq(prv_set_int(l, IPPROTO_TCP, TCP_NODELAY, 1), 0);
  pbl_test_assert_eq(close(s), 0);
  pbl_test_assert_eq(close(c), 0);
  prv_run();
  c = prv_nonblocking(AF_INET, SOCK_STREAM);
  pbl_test_assert_eq(connect(c,
                             (struct sockaddr *)&(struct sockaddr_in){
                               .sin_family = AF_INET,
                               .sin_port = htons(80U),
                               .sin_addr = {htonl(INADDR_LOOPBACK)}
                             },
                             sizeof(struct sockaddr_in)),
                     -1);
  prv_run();
  s = accept(l, nullptr, nullptr);
  pbl_test_assert(s >= 0);
  pbl_test_assert_eq(prv_get_int(s, SOL_SOCKET, SO_KEEPALIVE), 1);
  pbl_test_assert_eq(prv_get_int(s, IPPROTO_TCP, TCP_KEEPIDLE), 30);
  pbl_test_assert_eq(prv_get_int(s, IPPROTO_TCP, TCP_NODELAY), 1);

  pbl_test_assert_eq(prv_set_int(s, SOL_SOCKET, SO_KEEPALIVE, 0), 0);
  pbl_test_assert_eq(prv_get_int(s, SOL_SOCKET, SO_KEEPALIVE), 0);
  pbl_test_assert_eq(prv_set_int(s, IPPROTO_TCP, TCP_NODELAY, 0), 0);
  pbl_test_assert_eq(prv_get_int(s, IPPROTO_TCP, TCP_NODELAY), 0);
}

PBL_TEST(net_bsd, groups) {
  struct ip_mreq mreq = {.imr_multiaddr = {htonl(0xE0000180U)}};
  struct ipv6_mreq mreq6 = {
    .ipv6mr_multiaddr = {{0xFF, 0x02, [15] = 0x7B}},
    .ipv6mr_interface = 1U
  };
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  int s6 = socket(AF_INET6, SOCK_DGRAM, 0);

  pbl_test_assert(IN_MULTICAST(0xE0000180U));
  pbl_test_assert(!IN_MULTICAST(INADDR_LOOPBACK));
  pbl_test_assert(IN6_IS_ADDR_MULTICAST(&mreq6.ipv6mr_multiaddr));

  // By the address of the interface, or left to the stack
  memcpy(&mreq.imr_interface, s_our_ip.b, 4U);
  pbl_test_assert_eq(setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)), 0);
  pbl_test_assert_eq(setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)), -1);
  pbl_test_assert_eq(errno, EADDRINUSE);
  pbl_test_assert_eq(setsockopt(s, IPPROTO_IP, IP_DROP_MEMBERSHIP, &mreq, sizeof(mreq)), 0);
  mreq.imr_interface.s_addr = htonl(INADDR_ANY);
  pbl_test_assert_eq(setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)), 0);
  pbl_test_assert_eq(setsockopt(s, IPPROTO_IP, IP_DROP_MEMBERSHIP, &mreq, sizeof(mreq)), 0);
  pbl_test_assert_eq(setsockopt(s, IPPROTO_IP, IP_DROP_MEMBERSHIP, &mreq, sizeof(mreq)), -1);
  pbl_test_assert_eq(errno, EADDRNOTAVAIL);
  mreq.imr_interface.s_addr = htonl(0xC0000201U);
  pbl_test_assert_eq(setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)), -1);
  pbl_test_assert_eq(errno, EADDRNOTAVAIL);
  pbl_test_assert_eq(setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq) - 1U), -1);
  pbl_test_assert_eq(errno, EINVAL);

  pbl_test_assert_eq(setsockopt(s6, IPPROTO_IPV6, IPV6_JOIN_GROUP, &mreq6, sizeof(mreq6)), 0);
  pbl_test_assert_eq(setsockopt(s6, IPPROTO_IPV6, IPV6_LEAVE_GROUP, &mreq6, sizeof(mreq6)), 0);
  mreq6.ipv6mr_interface = 256U;
  pbl_test_assert_eq(setsockopt(s6, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, &mreq6, sizeof(mreq6)), -1);
  pbl_test_assert_eq(errno, ENODEV);
  pbl_test_assert_eq(setsockopt(s6, IPPROTO_IPV6, IPV6_JOIN_GROUP, &mreq6, 4U), -1);
  pbl_test_assert_eq(errno, EINVAL);
}

PBL_TEST(net_bsd, text) {
  struct in_addr a4;
  struct in6_addr a6;
  char buf[INET6_ADDRSTRLEN];

  pbl_test_assert_eq(htons(0x1234U), pbl_get_be16((const uint8_t[]){0x34, 0x12}));
  pbl_test_assert_eq(ntohs(htons(0x1234U)), 0x1234U);
  pbl_test_assert_eq(ntohl(htonl(0x12345678U)), 0x12345678U);
  pbl_test_assert_mem_eq(&(uint32_t){htonl(0x12345678U)}, "\x12\x34\x56\x78", 4U);

  pbl_test_assert_eq(inet_pton(AF_INET, "192.0.2.1", &a4), 1);
  pbl_test_assert_eq(a4.s_addr, htonl(0xC0000201U));
  pbl_test_assert_eq(inet_pton(AF_INET, "192.0.2", &a4), 0);
  pbl_test_assert_eq(inet_pton(AF_INET6, "2001:db8::1", &a6), 1);
  pbl_test_assert_eq(a6.s6_addr[0], 0x20U);
  pbl_test_assert_eq(a6.s6_addr[15], 1U);
  pbl_test_assert_eq(inet_pton(AF_INET6, "192.0.2.1", &a6), 0);
  pbl_test_assert_eq(inet_pton(AF_UNSPEC, "192.0.2.1", &a4), -1);
  pbl_test_assert_eq(errno, EAFNOSUPPORT);

  pbl_test_assert(inet_ntop(AF_INET, &a4, buf, sizeof(buf)) == buf);
  pbl_test_assert_str_eq(buf, "192.0.2.1");
  pbl_test_assert(inet_ntop(AF_INET6, &a6, buf, sizeof(buf)) == buf);
  pbl_test_assert_str_eq(buf, "2001:db8::1");
  pbl_test_assert(inet_ntop(AF_INET, &a4, buf, 9U) == nullptr);
  pbl_test_assert_eq(errno, ENOSPC);
  pbl_test_assert(inet_ntop(AF_INET, &a4, buf, 10U) == buf);
  pbl_test_assert(inet_ntop(AF_UNSPEC, &a4, buf, sizeof(buf)) == nullptr);
  pbl_test_assert_eq(errno, EAFNOSUPPORT);
}

static size_t prv_count(const struct addrinfo *ai) {
  size_t n = 0U;

  for (; ai != nullptr; ai = ai->ai_next) {
    n++;
  }

  return n;
}

PBL_TEST(net_bsd, getaddrinfo) {
  struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
  const struct sockaddr_in *in;
  const struct sockaddr_in6 *in6;
  struct addrinfo *res = nullptr;

  // An address and a port, for a socket of the type wanted
  pbl_test_assert_eq(getaddrinfo("192.0.2.1", "8080", &hints, &res), 0);
  pbl_test_assert_eq(prv_count(res), 1U);
  pbl_test_assert_eq(res->ai_family, AF_INET);
  pbl_test_assert_eq(res->ai_socktype, SOCK_STREAM);
  pbl_test_assert_eq(res->ai_protocol, IPPROTO_TCP);
  pbl_test_assert_eq(res->ai_addrlen, sizeof(*in));
  pbl_test_assert(res->ai_canonname == nullptr);
  in = (const struct sockaddr_in *)res->ai_addr;
  pbl_test_assert_eq(in->sin_family, AF_INET);
  pbl_test_assert_eq(in->sin_port, htons(8080U));
  pbl_test_assert_eq(in->sin_addr.s_addr, htonl(0xC0000201U));
  freeaddrinfo(res);

  // Of both types without one wanted, and of the family the address is
  pbl_test_assert_eq(getaddrinfo("2001:db8::1", nullptr, nullptr, &res), 0);
  pbl_test_assert_eq(prv_count(res), 2U);
  pbl_test_assert_eq(res->ai_family, AF_INET6);
  pbl_test_assert_eq(res->ai_socktype, SOCK_STREAM);
  pbl_test_assert_eq(res->ai_next->ai_socktype, SOCK_DGRAM);
  pbl_test_assert_eq(res->ai_next->ai_protocol, IPPROTO_UDP);
  pbl_test_assert_eq(res->ai_addrlen, sizeof(*in6));
  in6 = (const struct sockaddr_in6 *)res->ai_next->ai_addr;
  pbl_test_assert_eq(in6->sin6_family, AF_INET6);
  pbl_test_assert_eq(in6->sin6_port, 0U);
  pbl_test_assert_eq(in6->sin6_addr.s6_addr[15], 1U);
  freeaddrinfo(res);

  // Without a host, any address to bind to or the loopback one to connect to, IPv4 first
  hints = (struct addrinfo){.ai_flags = AI_PASSIVE, .ai_socktype = SOCK_DGRAM};
  pbl_test_assert_eq(getaddrinfo(nullptr, "53", &hints, &res), 0);
  pbl_test_assert_eq(prv_count(res), 2U);
  in = (const struct sockaddr_in *)res->ai_addr;
  pbl_test_assert_eq(in->sin_family, AF_INET);
  pbl_test_assert_eq(in->sin_addr.s_addr, htonl(INADDR_ANY));
  pbl_test_assert_eq(in->sin_port, htons(53U));
  in6 = (const struct sockaddr_in6 *)res->ai_next->ai_addr;
  pbl_test_assert_eq(in6->sin6_family, AF_INET6);
  pbl_test_assert(IN6_IS_ADDR_UNSPECIFIED(&in6->sin6_addr));
  freeaddrinfo(res);

  hints = (struct addrinfo){.ai_family = AF_INET6, .ai_protocol = IPPROTO_TCP};
  pbl_test_assert_eq(getaddrinfo(nullptr, "80", &hints, &res), 0);
  pbl_test_assert_eq(prv_count(res), 1U);
  pbl_test_assert_eq(res->ai_socktype, SOCK_STREAM);
  in6 = (const struct sockaddr_in6 *)res->ai_addr;
  pbl_test_assert(IN6_IS_ADDR_LOOPBACK(&in6->sin6_addr));
  freeaddrinfo(res);

  hints = (struct addrinfo){.ai_family = AF_INET, .ai_flags = AI_NUMERICHOST};
  pbl_test_assert_eq(getaddrinfo("2001:db8::1", "80", &hints, &res), EAI_NONAME);
  pbl_test_assert_eq(getaddrinfo("host.example", "80", &hints, &res), EAI_NONAME);
  pbl_test_assert_eq(getaddrinfo(nullptr, nullptr, nullptr, &res), EAI_NONAME);
  pbl_test_assert_eq(getaddrinfo("192.0.2.1", "http", nullptr, &res), EAI_SERVICE);
  pbl_test_assert_eq(getaddrinfo("192.0.2.1", "65536", nullptr, &res), EAI_SERVICE);
  pbl_test_assert_eq(getaddrinfo("192.0.2.1", "", nullptr, &res), EAI_SERVICE);
  hints = (struct addrinfo){.ai_flags = 0x8000};
  pbl_test_assert_eq(getaddrinfo("192.0.2.1", "80", &hints, &res), EAI_BADFLAGS);
  hints = (struct addrinfo){.ai_family = 99};
  pbl_test_assert_eq(getaddrinfo("192.0.2.1", "80", &hints, &res), EAI_FAMILY);
  hints = (struct addrinfo){.ai_socktype = 99};
  pbl_test_assert_eq(getaddrinfo("192.0.2.1", "80", &hints, &res), EAI_SOCKTYPE);
  hints = (struct addrinfo){.ai_socktype = SOCK_DGRAM, .ai_protocol = IPPROTO_TCP};
  pbl_test_assert_eq(getaddrinfo("192.0.2.1", "80", &hints, &res), EAI_SOCKTYPE);

  pbl_test_assert_str_eq(gai_strerror(EAI_NONAME), "Name or service not known");
  pbl_test_assert_str_eq(gai_strerror(0), "Unknown error");
}
