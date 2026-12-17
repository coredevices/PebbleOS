/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/msgq.h>
#include <pbl/kernel/types.h>
#include <pbl/net/net.h>

/**
 * @defgroup net_socket Sockets
 * @ingroup net
 * @brief Sockets for kernel threads: datagrams over UDP, streams over TCP.
 *
 * A socket is of one family, IPv4 or IPv6, and one type, and is named by a small non-negative
 * integer. Calls return 0, a length, or a negative errno, and may come from any thread; one socket
 * is used by one thread at a time.
 *
 * A socket is bound to a local port, given or picked at random among the dynamic ports, and
 * optionally to one of the interface's addresses. Only one socket of a family and type holds a
 * port, except the connections a listening socket accepts on its port.
 *
 * Datagram sockets: a connected socket sends to its peer by default and only receives from it.
 * A socket receives the datagrams to its port sent to the groups any socket joined, with
 * pbl_net_join(), unless it is bound to another address; datagrams it sends to groups stay on the
 * link. Datagrams received are copied into a buffer of the socket, of @c CONFIG_NET_UDP_RX_BYTES
 * bytes; those that find no room are dropped, as those to a port no socket holds, which are
 * answered with an ICMP port unreachable error. Datagrams are sent at once, never fragmented: one
 * larger than the link carries is refused.
 *
 * Stream sockets: a socket connects to a peer, or listens and accepts connections. Each
 * connection has a send buffer of @c CONFIG_NET_TCP_TX_BYTES bytes and a receive buffer of
 * @c CONFIG_NET_TCP_RX_BYTES bytes; sending queues what fits and receiving takes what is there.
 * Closing a socket lets its connection finish sending on its own, or resets it if data it
 * received was left unread.
 *
 * A thread waits in the calls, waits for any of several sockets with pbl_net_poll(), or has a
 * message posted to a queue of its own when something changes for a socket, with
 * pbl_net_set_notify(), then calls without waiting until @c -EAGAIN:
 *
 * @code{.c}
 * static const struct event s_readable = {.type = EVENT_SOCKET};
 *
 * s = pbl_net_socket(PBL_NET_IPV6, PBL_NET_DGRAM);
 * ret = pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = PBL_NET_IPV6, .port = 7});
 * ret = pbl_net_set_notify(s, &s_events, &s_readable);
 * ...
 * // Until -EAGAIN; a datagram too large for buf is dropped and the next ones taken
 * while ((len = pbl_net_recvfrom(s, buf, sizeof(buf), &from, PBL_NO_WAIT)) >= 0 ||
 *        len == -EMSGSIZE) {
 *   if (len >= 0) {
 *     (void)pbl_net_sendto(s, buf, (size_t)len, &from);
 *   }
 * }
 * @endcode
 * @{
 */

/** @brief Address family. */
enum pbl_net_family {
  /** IPv4. */
  PBL_NET_IPV4 = 1,
  /** IPv6. */
  PBL_NET_IPV6 = 2,
};

/** @brief Socket type. */
enum pbl_net_sock_type {
  /** Datagrams, over UDP. */
  PBL_NET_DGRAM = 1,
  /** A stream of bytes, over TCP. */
  PBL_NET_STREAM = 2,
};

/** @brief Socket address: an address of a family and a port. */
struct pbl_net_sockaddr {
  /** Family, a @ref pbl_net_family. */
  uint8_t family;
  /**
   * Interface, from 1 on: the one a datagram or a connection came on, and, given with a
   * destination, the one to send by, as a link-local address needs with several interfaces. 0
   * lets the stack pick.
   */
  uint8_t scope;
  /** Port, in host order; 0 for any. */
  uint16_t port;
  /** Address of the family; all zeros for any. */
  union {
    /** IPv4 address. */
    struct pbl_net_ipv4_addr ipv4;
    /** IPv6 address. */
    struct pbl_net_ipv6_addr ipv6;
  };
};

/**
 * @brief Open a socket.
 *
 * @param family @ref pbl_net_family.
 * @param type @ref pbl_net_sock_type.
 * @return The socket, @c -EAFNOSUPPORT for an unknown family, @c -EPROTONOSUPPORT for an unknown
 * type, @c -EMFILE with every socket or connection in use, or @c -ENETDOWN before
 * pbl_net_init().
 */
int pbl_net_socket(enum pbl_net_family family, enum pbl_net_sock_type type);

/**
 * @brief Bind a socket to a local address and port.
 *
 * A socket bound to an address sends from it, and so only by the interface that has it, or by
 * the loopback one.
 *
 * @param s Socket, not bound yet.
 * @param addr Local address of the socket's family, any or one of the interface's, and port, or 0
 * for one picked at random.
 * @return 0, @c -EBADF for a socket not open, @c -EINVAL if already bound, @c -EAFNOSUPPORT for
 * another family, @c -EADDRNOTAVAIL for an address that is not the interface's,
 * @c -EADDRINUSE for a port another socket holds, or @c -EAGAIN without a free port.
 */
int pbl_net_bind(int s, const struct pbl_net_sockaddr *addr);

/**
 * @brief Connect a socket to a peer.
 *
 * The socket is bound first if it is not. A datagram socket then sends to the peer by default and
 * receives from it only, at once. A stream socket opens a connection, waiting for it.
 *
 * @param s Socket.
 * @param addr Peer, of the socket's family, with a unicast address and a port.
 * @param timeout How long a stream socket waits for the connection; with @ref PBL_NO_WAIT it
 * returns @c -EINPROGRESS, and later calls tell how it went.
 * @return 0, @c -EBADF, @c -EAFNOSUPPORT, @c -EINVAL for a peer without an address or port, or
 * with a loopback address no loopback interface reaches, @c -EINPROGRESS or @c -EALREADY while
 * connecting, @c -EISCONN if connected or listening, @c -EADDRNOTAVAIL without a local address
 * for the interface the peer is reached by or with another connection between the same addresses
 * and ports, @c -ECONNREFUSED, @c -ETIMEDOUT, or an error of pbl_net_bind().
 */
int pbl_net_connect(int s, const struct pbl_net_sockaddr *addr, pbl_timeout_t timeout);

/**
 * @brief Listen for connections on a stream socket.
 *
 * The socket is bound first if it is not.
 *
 * @param s Stream socket, neither connected nor connecting.
 * @param backlog Connections waiting to be accepted, handshakes in progress among them; past it,
 * connections are answered with SYN cookies.
 * @return 0, @c -EBADF, @c -EOPNOTSUPP for a datagram socket, @c -EINVAL if connected, or an error
 * of pbl_net_bind().
 */
int pbl_net_listen(int s, int backlog);

/**
 * @brief Accept a connection.
 *
 * @param s Listening socket.
 * @param[out] from Peer of the connection, or NULL.
 * @param timeout How long to wait for one.
 * @return The socket of the connection, @c -EBADF, @c -EOPNOTSUPP for a datagram socket,
 * @c -EINVAL if not listening, @c -EAGAIN without one in time, or @c -EMFILE without a free
 * socket, the connection staying queued.
 */
int pbl_net_accept(int s, struct pbl_net_sockaddr *from, pbl_timeout_t timeout);

/**
 * @brief Send on a connected socket.
 *
 * A stream socket queues what fits in its send buffer, waiting for room; a datagram socket sends
 * one datagram to its peer.
 *
 * @param s Socket.
 * @param data Data.
 * @param len Length of the data.
 * @param timeout How long a stream socket waits for room.
 * @return Bytes sent or queued, @c -EBADF, @c -ENOTCONN, @c -EAGAIN without room in time,
 * @c -EPIPE after pbl_net_shutdown(), the error a connection ended with, or an error of
 * pbl_net_sendto().
 */
int pbl_net_send(int s, const void *data, size_t len, pbl_timeout_t timeout);

/**
 * @brief Receive on a connected socket.
 *
 * @param s Socket.
 * @param[out] buf Data.
 * @param len Size of @p buf.
 * @param timeout How long to wait for data.
 * @return Bytes received, 0 at the end of a stream, @c -EBADF, @c -ENOTCONN, @c -EAGAIN without
 * data in time, the error a connection ended with: @c -ECONNRESET, @c -ECONNREFUSED or
 * @c -ETIMEDOUT, or an error of pbl_net_recvfrom().
 */
int pbl_net_recv(int s, void *buf, size_t len, pbl_timeout_t timeout);

/**
 * @brief Send a datagram.
 *
 * The socket is bound first if it is not.
 *
 * @param s Datagram socket.
 * @param data Payload.
 * @param len Length of the payload.
 * @param to Destination, or NULL for the peer of a connected socket.
 * @return Length of the payload, @c -EBADF, @c -EOPNOTSUPP for a stream socket,
 * @c -EDESTADDRREQ without a destination, @c -EAFNOSUPPORT, @c -EINVAL for a destination without
 * an address or port, an IPv4 multicast one, or a loopback one no loopback interface reaches,
 * @c -EMSGSIZE for a datagram the link cannot carry whole, @c -ENOBUFS without a free buffer,
 * @c -EADDRNOTAVAIL without a source address for the interface the destination is reached by,
 * @c -ENETUNREACH without a route, or @c -ENETDOWN while the link is down.
 */
int pbl_net_sendto(int s, const void *data, size_t len, const struct pbl_net_sockaddr *to);

/**
 * @brief Receive a datagram, or from a stream.
 *
 * @param s Socket.
 * @param[out] buf Payload.
 * @param len Size of @p buf.
 * @param[out] from Source of the datagram, or peer of the stream, or NULL.
 * @param timeout How long to wait.
 * @return Length received, as pbl_net_recv() for a stream, @c -EBADF, @c -EAGAIN without a
 * datagram in time, or @c -EMSGSIZE if it did not fit in @p buf, dropping it.
 */
int pbl_net_recvfrom(int s, void *buf, size_t len, struct pbl_net_sockaddr *from,
                     pbl_timeout_t timeout);

/**
 * @brief Get the local address and port of a socket.
 *
 * @param s Socket.
 * @param[out] addr Address and port the socket is bound to: port 0 before it is, and any address
 * for a datagram socket or a listening one bound to none. A connection has the address it sends
 * from.
 * @return 0 or @c -EBADF.
 */
int pbl_net_get_local(int s, struct pbl_net_sockaddr *addr);

/**
 * @brief Get the peer of a socket.
 *
 * @param s Socket.
 * @param[out] addr Address and port of the peer of a connected datagram socket, or of a
 * connection.
 * @return 0, @c -EBADF, or @c -ENOTCONN without a peer.
 */
int pbl_net_get_peer(int s, struct pbl_net_sockaddr *addr);

/**
 * @brief Keep a socket to one interface.
 *
 * It then sends by that interface alone, by its networks and its gateway whatever the others
 * have, and takes only what comes on it. Set before connecting or listening.
 *
 * @param s Socket.
 * @param ifindex Interface, or 0 for any again.
 * @return 0, @c -EBADF, @c -ENODEV without such an interface, or @c -EISCONN for a stream socket
 * connected or listening.
 */
int pbl_net_bind_to_if(int s, int ifindex);

/**
 * @brief Finish sending on a stream socket.
 *
 * The connection sends what is queued, then the end of the stream; receiving goes on.
 *
 * @param s Stream socket.
 * @return 0, @c -EBADF, @c -EOPNOTSUPP for a datagram socket, @c -ENOTCONN, or the error the
 * connection ended with.
 */
int pbl_net_shutdown(int s);

/**
 * @brief Be told when something changes for a socket.
 *
 * Data or a connection waiting, room to send, a connection opening or ending: @p msg is posted
 * to @p q without waiting. It is posted at once for a stream socket, or a datagram socket with
 * datagrams waiting, and again with the next change if the queue was full. The thread then calls
 * without waiting until @c -EAGAIN, so that what comes next posts again.
 *
 * @param s Socket.
 * @param q Queue, or NULL to stop.
 * @param msg Message, of the queue's message size, which stays in use.
 * @return 0 or @c -EBADF.
 */
int pbl_net_set_notify(int s, struct pbl_msgq *q, const void *msg);

/**
 * @brief Join a multicast group.
 *
 * Datagrams to the group come in, to the socket bound to their port, as long as one socket is in
 * it; routers and switches on the link are told, with IGMP or MLD. Closing the socket leaves its
 * groups.
 *
 * A group is joined on one interface: the one its scope names, else the one the socket is kept to
 * with pbl_net_bind_to_if(), else the one packets to the group leave by.
 *
 * @param s Datagram socket.
 * @param group Group, of the socket's family; the port is not used.
 * @return 0, @c -EBADF, @c -EOPNOTSUPP for a stream socket, @c -EINVAL for an address that is not
 * a group, @c -ENODEV without an interface to join it on, the loopback one not being one,
 * @c -EADDRINUSE for a group the socket is in, or @c -ENOBUFS with @c CONFIG_NET_MCAST_GROUPS
 * groups joined on the interface already.
 */
int pbl_net_join(int s, const struct pbl_net_sockaddr *group);

/**
 * @brief Leave a multicast group.
 *
 * @param s Datagram socket.
 * @param group Group, as joined.
 * @return 0, @c -EBADF, @c -EOPNOTSUPP for a stream socket, @c -EINVAL for an address that is not
 * a group, @c -ENODEV without such an interface, or @c -EADDRNOTAVAIL for a group the socket is
 * not in.
 */
int pbl_net_leave(int s, const struct pbl_net_sockaddr *group);

/** @brief Keepalive of a stream socket: when and how often to probe an idle peer. */
struct pbl_net_keepalive {
  /** Seconds without receiving anything before the first probe, at least 1. */
  uint16_t idle_s;
  /** Seconds between probes unanswered, at least 1. */
  uint16_t interval_s;
  /** Probes unanswered before the connection is given up, at least 1. */
  uint8_t count;
};

/**
 * @brief Probe the peer of an idle connection.
 *
 * Off by default. A connection that receives nothing for @ref pbl_net_keepalive.idle_s, with
 * nothing to send, sends an empty segment that the peer acknowledges, then again every
 * @ref pbl_net_keepalive.interval_s until it does; after @ref pbl_net_keepalive.count probes
 * unanswered the connection is reset, its socket getting @c -ETIMEDOUT. Each of these times may
 * come up to a second late. Connections that a listening socket accepts take its keepalive.
 *
 * @param s Stream socket.
 * @param ka Keepalive, or NULL to turn it off.
 * @return 0, @c -EBADF, @c -EOPNOTSUPP for a datagram socket, or @c -EINVAL for a value of 0.
 */
int pbl_net_set_keepalive(int s, const struct pbl_net_keepalive *ka);

/**
 * @brief Send small segments at once on a stream socket.
 *
 * Off by default: data less than a segment waits while data sent before is not acknowledged, so
 * that many small writes go as few segments. For requests and answers written in pieces, which
 * would wait for the peer's delayed acknowledgments. Connections that a listening socket accepts
 * take its setting.
 *
 * @param s Stream socket.
 * @param on Whether small segments go at once.
 * @return 0, @c -EBADF, or @c -EOPNOTSUPP for a datagram socket.
 */
int pbl_net_set_nodelay(int s, bool on);

/** @brief Data, a connection or the end of the stream to receive. */
#define PBL_NET_POLLIN 0x01U
/** @brief Room to send. */
#define PBL_NET_POLLOUT 0x02U
/** @brief The connection failed or was reset; always reported. */
#define PBL_NET_POLLERR 0x04U
/** @brief The connection is over; always reported. */
#define PBL_NET_POLLHUP 0x08U
/** @brief Not a socket; always reported. */
#define PBL_NET_POLLNVAL 0x10U

/** @brief A socket to wait for, with pbl_net_poll(). */
struct pbl_net_pollfd {
  /** Socket, or a negative number for none. */
  int fd;
  /** What to wait for: @ref PBL_NET_POLLIN, @ref PBL_NET_POLLOUT, or both. */
  uint8_t events;
  /** What is ready: of @ref events, and errors. */
  uint8_t revents;
};

/**
 * @brief Wait until any of several sockets is ready.
 *
 * A stream socket is ready to receive with data waiting, the peer's end of the stream, or an
 * error, and a listening one with a connection to accept; ready to send once connected with room
 * in its send buffer. A datagram socket is ready to receive with a datagram waiting, and always
 * ready to send.
 *
 * @param fds Sockets, their @ref pbl_net_pollfd.revents set.
 * @param n Number of @p fds.
 * @param timeout How long to wait.
 * @return Number of sockets ready, 0 if none was in time, @c -EINVAL without @p fds, or
 * @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_poll(struct pbl_net_pollfd *fds, size_t n, pbl_timeout_t timeout);

/**
 * @brief Close a socket.
 *
 * A datagram socket drops the datagrams waiting. A stream socket's connection sends what is
 * queued and ends on its own, or is reset if data it received was left unread; a listening
 * socket's connections not accepted are reset.
 *
 * @param s Socket.
 * @return 0 or @c -EBADF.
 */
int pbl_net_close(int s);

/** @} */
