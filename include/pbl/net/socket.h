/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/msgq.h>
#include <pbl/kernel/types.h>
#include <pbl/net/net.h>

/**
 * @defgroup net_socket Sockets
 * @ingroup net
 * @brief Sockets for kernel threads: datagrams over UDP.
 *
 * A socket is of one family, IPv4 or IPv6, and is named by a small non-negative integer. Calls
 * return 0, a length, or a negative errno, and may come from any thread; one socket is used by one
 * thread at a time.
 *
 * A socket is bound to a local port, given or picked at random among the dynamic ports, and
 * optionally to one of the interface's addresses. Only one socket of a family holds a port. A
 * connected socket sends to its peer by default and only receives from it.
 *
 * Datagrams received are copied into a buffer of the socket, of @c CONFIG_NET_UDP_RX_BYTES bytes;
 * those that find no room are dropped, as those to a port no socket holds, which are answered
 * with an ICMP port unreachable error. Datagrams are sent at once, never fragmented: one larger
 * than the link carries is refused.
 *
 * A thread waits in pbl_net_recvfrom(), or has a message posted to a queue of its own once
 * datagrams are waiting, with pbl_net_set_notify(), then receives them without waiting until
 * @c -EAGAIN:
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
};

/** @brief Socket address: an address of a family and a port. */
struct pbl_net_sockaddr {
  /** Family, a @ref pbl_net_family. */
  uint8_t family;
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
 * type, @c -EMFILE with every socket in use, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_socket(enum pbl_net_family family, enum pbl_net_sock_type type);

/**
 * @brief Bind a socket to a local address and port.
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
 * @brief Set the peer of a socket.
 *
 * The socket is bound first if it is not. It then sends to the peer by default and receives from
 * it only.
 *
 * @param s Socket.
 * @param addr Peer, of the socket's family, with an address and a port.
 * @return 0, @c -EBADF, @c -EAFNOSUPPORT, @c -EINVAL for a peer without an address or port, or an
 * error of pbl_net_bind().
 */
int pbl_net_connect(int s, const struct pbl_net_sockaddr *addr);

/**
 * @brief Send a datagram.
 *
 * The socket is bound first if it is not.
 *
 * @param s Socket.
 * @param data Payload.
 * @param len Length of the payload.
 * @param to Destination, or NULL for the peer of a connected socket.
 * @return 0, @c -EBADF, @c -EDESTADDRREQ without a destination, @c -EAFNOSUPPORT,
 * @c -EINVAL for a destination without an address or port, or an IPv4 multicast one,
 * @c -EMSGSIZE for a datagram the link cannot carry whole, @c -ENOBUFS without a free buffer,
 * @c -EADDRNOTAVAIL without a source address, @c -ENETUNREACH without a route, or
 * @c -ENETDOWN while the link is down.
 */
int pbl_net_sendto(int s, const void *data, size_t len, const struct pbl_net_sockaddr *to);

/**
 * @brief Receive a datagram.
 *
 * @param s Socket.
 * @param[out] buf Payload.
 * @param len Size of @p buf.
 * @param[out] from Source of the datagram, or NULL.
 * @param timeout How long to wait for one.
 * @return Length of the datagram, @c -EBADF, @c -EAGAIN without one in time, or @c -EMSGSIZE if
 * it did not fit in @p buf, dropping it.
 */
int pbl_net_recvfrom(int s, void *buf, size_t len, struct pbl_net_sockaddr *from,
                     pbl_timeout_t timeout);

/**
 * @brief Be told when datagrams are waiting.
 *
 * Once datagrams are waiting where none were, @p msg is posted to @p q without waiting; it is
 * posted at once if some already are, and again with the next datagram if the queue was full.
 * The thread then receives until @c -EAGAIN, so that the next datagram posts again.
 *
 * @param s Socket.
 * @param q Queue, or NULL to stop.
 * @param msg Message, of the queue's message size, which stays in use.
 * @return 0 or @c -EBADF.
 */
int pbl_net_set_notify(int s, struct pbl_msgq *q, const void *msg);

/**
 * @brief Close a socket, dropping the datagrams waiting.
 *
 * @param s Socket.
 * @return 0 or @c -EBADF.
 */
int pbl_net_close(int s);

/** @} */
