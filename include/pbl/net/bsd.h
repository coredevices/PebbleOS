/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

// The C library's own, before close(), fcntl() and select() are given to the sockets below
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <fcntl.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

/**
 * @defgroup net_bsd BSD sockets
 * @ingroup net
 * @brief The sockets under their standard names, for code written for them.
 *
 * With @c CONFIG_NET_BSD_SOCKETS, this header declares socket(), bind(), connect(), listen(),
 * accept(), send(), recv(), sendto(), recvfrom(), shutdown(), close(), getsockname(),
 * getpeername(), getsockopt(), setsockopt(), fcntl(), poll(), select(), getaddrinfo(),
 * freeaddrinfo(), gai_strerror(), inet_pton() and inet_ntop(), with their types and constants.
 * They are the sockets of @ref net_socket, by the same descriptors, so that a socket may be used
 * through both; calls return -1 and set @c errno where those return a negative errno.
 *
 * @code{.c}
 * struct sockaddr_in6 addr = {.sin6_family = AF_INET6, .sin6_port = htons(7)};
 *
 * s = socket(AF_INET6, SOCK_DGRAM, 0);
 * ret = bind(s, (struct sockaddr *)&addr, sizeof(addr));
 * len = recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr *)&from, &from_len);
 * @endcode
 *
 * Code that includes the standard headers instead, @c sys/socket.h, @c netinet/in.h,
 * @c netinet/tcp.h, @c arpa/inet.h, @c netdb.h, @c poll.h and @c sys/select.h, builds with the
 * directory @c include/pbl/net/bsd in front of its include path, as the @c pbl_net_bsd CMake
 * library adds to what links to it.
 *
 * The names are those of the C library where it has them: this header is not for a file that
 * also needs the sockets of a host, and in a file that includes it close(), fcntl() and select()
 * take sockets only.
 *
 * What differs from other systems:
 * - A socket is of one family: an IPv6 socket does not take IPv4, and @c IPV6_V6ONLY cannot be
 *   turned off.
 * - The flags of send() and recv() are @c MSG_DONTWAIT and @c MSG_NOSIGNAL; no signal is ever
 *   raised.
 * - shutdown() of the receiving side alone does nothing.
 * - @c SO_REUSEADDR and @c SO_BROADCAST are taken and always on: a listening socket binds to a
 *   port its earlier connections still use, and datagrams go to broadcast addresses.
 * - getaddrinfo() takes numeric ports only, tells no canonical name and gives the IPv4 addresses
 *   of a name before its IPv6 ones.
 * - read(), write() and ioctl() do not take sockets.
 * @{
 */

#if !defined(__socklen_t_defined) && !defined(_SOCKLEN_T) && !defined(_SOCKLEN_T_DECLARED)
#define __socklen_t_defined
#define _SOCKLEN_T
#define _SOCKLEN_T_DECLARED
/** @brief Length of a socket address or option. */
typedef uint32_t socklen_t;
#endif

#if !defined(_SA_FAMILY_T) && !defined(_SA_FAMILY_T_DECLARED)
#define _SA_FAMILY_T
#define _SA_FAMILY_T_DECLARED
/** @brief Address family. */
typedef uint8_t sa_family_t;
#endif

#if !defined(__in_addr_t_defined) && !defined(_IN_ADDR_T) && !defined(_IN_ADDR_T_DECLARED)
#define __in_addr_t_defined
#define _IN_ADDR_T
#define _IN_ADDR_T_DECLARED
/** @brief IPv4 address, in network order. */
typedef uint32_t in_addr_t;
#endif

#if !defined(_IN_PORT_T) && !defined(_IN_PORT_T_DECLARED)
#define _IN_PORT_T
#define _IN_PORT_T_DECLARED
/** @brief Port, in network order. */
typedef uint16_t in_port_t;
#endif

/** @brief No family. */
#define AF_UNSPEC 0
/** @brief IPv4. */
#define AF_INET 2
/** @brief IPv6. */
#define AF_INET6 10
/** @brief As @ref AF_UNSPEC. */
#define PF_UNSPEC AF_UNSPEC
/** @brief As @ref AF_INET. */
#define PF_INET AF_INET
/** @brief As @ref AF_INET6. */
#define PF_INET6 AF_INET6

/** @brief A stream of bytes, over TCP. */
#define SOCK_STREAM 1
/** @brief Datagrams, over UDP. */
#define SOCK_DGRAM 2

/** @brief IPv4 options. */
#define IPPROTO_IP 0
/** @brief TCP. */
#define IPPROTO_TCP 6
/** @brief UDP. */
#define IPPROTO_UDP 17
/** @brief IPv6 options. */
#define IPPROTO_IPV6 41

/** @brief Do not wait in this call. */
#define MSG_DONTWAIT 0x40
/** @brief Taken, as no signal is ever raised. */
#define MSG_NOSIGNAL 0x4000

/** @brief Stop receiving: does nothing. */
#define SHUT_RD 0
/** @brief Finish sending. */
#define SHUT_WR 1
/** @brief As @ref SHUT_WR. */
#define SHUT_RDWR 2

/** @brief Largest backlog of listen(). */
#define SOMAXCONN 255

/** @brief Options of the socket itself. */
#define SOL_SOCKET 1

/** @brief int, always 1. */
#define SO_REUSEADDR 2
/** @brief int, read only: @ref SOCK_STREAM or @ref SOCK_DGRAM. */
#define SO_TYPE 3
/** @brief int, read only: the errno a connection failed or ended with, or 0. */
#define SO_ERROR 4
/** @brief int, always 1. */
#define SO_BROADCAST 6
/** @brief int: probe the peer of an idle connection, as @c TCP_KEEPIDLE and others tell. */
#define SO_KEEPALIVE 9
/** @brief struct timeval: how long recv(), recvfrom() and accept() wait, 0 for ever. */
#define SO_RCVTIMEO 20
/** @brief struct timeval: how long send() and connect() wait, 0 for ever. */
#define SO_SNDTIMEO 21
/** @brief Name of the one interface the socket uses, write only; empty for any. */
#define SO_BINDTODEVICE 25
/** @brief int, read only: @ref IPPROTO_TCP or @ref IPPROTO_UDP. */
#define SO_PROTOCOL 38
/** @brief int, read only: @ref AF_INET or @ref AF_INET6. */
#define SO_DOMAIN 39

/** @brief struct ip_mreq, write only: join an IPv4 group. */
#define IP_ADD_MEMBERSHIP 35
/** @brief struct ip_mreq, write only: leave an IPv4 group. */
#define IP_DROP_MEMBERSHIP 36

/** @brief struct ipv6_mreq, write only: join an IPv6 group. */
#define IPV6_JOIN_GROUP 20
/** @brief struct ipv6_mreq, write only: leave an IPv6 group. */
#define IPV6_LEAVE_GROUP 21
/** @brief As @ref IPV6_JOIN_GROUP. */
#define IPV6_ADD_MEMBERSHIP IPV6_JOIN_GROUP
/** @brief As @ref IPV6_LEAVE_GROUP. */
#define IPV6_DROP_MEMBERSHIP IPV6_LEAVE_GROUP
/** @brief int, always 1. */
#define IPV6_V6ONLY 26

/** @brief int: send small segments at once. */
#define TCP_NODELAY 1
/** @brief int: seconds a connection is idle before the first keepalive probe, 7200 at first. */
#define TCP_KEEPIDLE 4
/** @brief int: seconds between keepalive probes, 75 at first. */
#define TCP_KEEPINTVL 5
/** @brief int: keepalive probes unanswered before the connection is given up, 9 at first. */
#define TCP_KEEPCNT 6

/** @brief Room for an IPv4 address as text. */
#define INET_ADDRSTRLEN 16
/** @brief Room for an IPv6 address as text. */
#define INET6_ADDRSTRLEN 46

/** @brief Any IPv4 address, in host order. */
#define INADDR_ANY ((in_addr_t)0x00000000U)
/** @brief The IPv4 loopback address, in host order. */
#define INADDR_LOOPBACK ((in_addr_t)0x7F000001U)
/** @brief The IPv4 limited broadcast address, in host order. */
#define INADDR_BROADCAST ((in_addr_t)0xFFFFFFFFU)
/** @brief No IPv4 address. */
#define INADDR_NONE ((in_addr_t)0xFFFFFFFFU)

/** @brief Any IPv6 address, to initialize a struct in6_addr. */
#define IN6ADDR_ANY_INIT {{0}}
/** @brief The IPv6 loopback address, to initialize a struct in6_addr. */
#define IN6ADDR_LOOPBACK_INIT {{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}}

/** @brief A socket address of any family. */
struct sockaddr {
  /** Family. */
  sa_family_t sa_family;
  /** The rest, as the family has it. */
  char sa_data[16 - sizeof(sa_family_t)];
};

/** @brief Room for a socket address of any family. */
struct sockaddr_storage {
  /** Family. */
  sa_family_t ss_family;
  /** @cond */
  uint32_t ss_align;
  char ss_pad[24];
  /** @endcond */
};

/** @brief IPv4 address. */
struct in_addr {
  /** Address, in network order. */
  in_addr_t s_addr;
};

/** @brief IPv6 address. */
struct in6_addr {
  /** Address. */
  uint8_t s6_addr[16];
};

/** @brief IPv4 socket address. */
struct sockaddr_in {
  /** @ref AF_INET. */
  sa_family_t sin_family;
  /** Port, in network order. */
  in_port_t sin_port;
  /** Address. */
  struct in_addr sin_addr;
  /** @cond */
  char sin_zero[8];
  /** @endcond */
};

/** @brief IPv6 socket address. */
struct sockaddr_in6 {
  /** @ref AF_INET6. */
  sa_family_t sin6_family;
  /** Port, in network order. */
  in_port_t sin6_port;
  /** Not used. */
  uint32_t sin6_flowinfo;
  /** Address. */
  struct in6_addr sin6_addr;
  /** Interface, as a link-local address needs with several: its index, or 0. */
  uint32_t sin6_scope_id;
};

/** @brief An IPv4 group to join or leave. */
struct ip_mreq {
  /** Group. */
  struct in_addr imr_multiaddr;
  /** Address of the interface, or @ref INADDR_ANY for the stack to pick. */
  struct in_addr imr_interface;
};

/** @brief An IPv6 group to join or leave. */
struct ipv6_mreq {
  /** Group. */
  struct in6_addr ipv6mr_multiaddr;
  /** Index of the interface, or 0 for the stack to pick. */
  unsigned int ipv6mr_interface;
};

/** @brief Data, a connection or the end of the stream to receive. */
#define POLLIN 0x001
/** @brief Room to send. */
#define POLLOUT 0x004
/** @brief The connection failed or was reset; always reported. */
#define POLLERR 0x008
/** @brief The connection is over; always reported. */
#define POLLHUP 0x010
/** @brief Not a socket; always reported. */
#define POLLNVAL 0x020

/** @brief Number of sockets given to poll(). */
typedef unsigned int nfds_t;

/** @brief A socket to wait for, with poll(). */
struct pollfd {
  /** Socket, or a negative number for none. */
  int fd;
  /** What to wait for. */
  short events;
  /** What is ready. */
  short revents;
};

/** @brief For a socket to bind(): any address without a host. */
#define AI_PASSIVE 0x0001
/** @brief The host is an address: no name is resolved. */
#define AI_NUMERICHOST 0x0004
/** @brief Taken, families are not told apart by the addresses the device has. */
#define AI_ADDRCONFIG 0x0020
/** @brief Taken, as a service is always a port number. */
#define AI_NUMERICSERV 0x0400

/** @brief The name could not be resolved now. */
#define EAI_AGAIN 2
/** @brief Flags that are not known. */
#define EAI_BADFLAGS 3
/** @brief The servers failed. */
#define EAI_FAIL 4
/** @brief A family that is not known. */
#define EAI_FAMILY 5
/** @brief No memory. */
#define EAI_MEMORY 6
/** @brief No such host, or neither host nor service given. */
#define EAI_NONAME 8
/** @brief A service that is not a port number. */
#define EAI_SERVICE 9
/** @brief A socket type that is not known. */
#define EAI_SOCKTYPE 10
/** @brief Another error, in @c errno. */
#define EAI_SYSTEM 11

/** @brief An address a host and service resolve to, from getaddrinfo(). */
struct addrinfo {
  /** Flags, as given. */
  int ai_flags;
  /** @ref AF_INET or @ref AF_INET6. */
  int ai_family;
  /** @ref SOCK_STREAM or @ref SOCK_DGRAM. */
  int ai_socktype;
  /** @ref IPPROTO_TCP or @ref IPPROTO_UDP. */
  int ai_protocol;
  /** Length of @ref ai_addr. */
  socklen_t ai_addrlen;
  /** Address and port. */
  struct sockaddr *ai_addr;
  /** Always NULL. */
  char *ai_canonname;
  /** Next address, or NULL. */
  struct addrinfo *ai_next;
};

/** @cond */

extern const struct in6_addr pbl_net_bsd_in6addr_any;
extern const struct in6_addr pbl_net_bsd_in6addr_loopback;

int pbl_net_bsd_socket(int domain, int type, int protocol);
int pbl_net_bsd_bind(int s, const struct sockaddr *addr, socklen_t len);
int pbl_net_bsd_connect(int s, const struct sockaddr *addr, socklen_t len);
int pbl_net_bsd_listen(int s, int backlog);
int pbl_net_bsd_accept(int s, struct sockaddr *addr, socklen_t *len);
ssize_t pbl_net_bsd_sendto(int s, const void *data, size_t len, int flags,
                           const struct sockaddr *to, socklen_t to_len);
ssize_t pbl_net_bsd_recvfrom(int s, void *buf, size_t len, int flags, struct sockaddr *from,
                             socklen_t *from_len);
int pbl_net_bsd_shutdown(int s, int how);
int pbl_net_bsd_close(int s);
int pbl_net_bsd_getsockname(int s, struct sockaddr *addr, socklen_t *len);
int pbl_net_bsd_getpeername(int s, struct sockaddr *addr, socklen_t *len);
int pbl_net_bsd_getsockopt(int s, int level, int name, void *val, socklen_t *len);
int pbl_net_bsd_setsockopt(int s, int level, int name, const void *val, socklen_t len);
int pbl_net_bsd_fcntl(int s, int cmd, ...);
int pbl_net_bsd_poll(struct pollfd *fds, nfds_t n, int timeout_ms);
int pbl_net_bsd_select(int n, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
                       struct timeval *timeout);
int pbl_net_bsd_getaddrinfo(const char *host, const char *service, const struct addrinfo *hints,
                            struct addrinfo **res);
void pbl_net_bsd_freeaddrinfo(struct addrinfo *res);
const char *pbl_net_bsd_gai_strerror(int err);
int pbl_net_bsd_inet_pton(int af, const char *src, void *dst);
const char *pbl_net_bsd_inet_ntop(int af, const void *src, char *dst, socklen_t size);

static inline uint16_t pbl_net_bsd_swap16(uint16_t v) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  return (uint16_t)((v << 8) | (v >> 8));
#else
  return v;
#endif
}

static inline uint32_t pbl_net_bsd_swap32(uint32_t v) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  return (v << 24) | ((v & 0x0000FF00U) << 8) | ((v & 0x00FF0000U) >> 8) | (v >> 24);
#else
  return v;
#endif
}

/** @endcond */

/** @brief Any IPv6 address. */
#define in6addr_any pbl_net_bsd_in6addr_any
/** @brief The IPv6 loopback address. */
#define in6addr_loopback pbl_net_bsd_in6addr_loopback

#undef htons
#undef ntohs
#undef htonl
#undef ntohl
/** @brief A 16-bit value from host to network order. */
#define htons(v) pbl_net_bsd_swap16(v)
/** @brief A 16-bit value from network to host order. */
#define ntohs(v) pbl_net_bsd_swap16(v)
/** @brief A 32-bit value from host to network order. */
#define htonl(v) pbl_net_bsd_swap32(v)
/** @brief A 32-bit value from network to host order. */
#define ntohl(v) pbl_net_bsd_swap32(v)

/** @brief Whether an IPv4 address in host order is a group. */
#define IN_MULTICAST(a) (((in_addr_t)(a) & 0xF0000000U) == 0xE0000000U)
/** @brief Whether an IPv6 address is the unspecified one. */
#define IN6_IS_ADDR_UNSPECIFIED(a) \
  (memcmp((a), &pbl_net_bsd_in6addr_any, sizeof(struct in6_addr)) == 0)
/** @brief Whether an IPv6 address is the loopback one. */
#define IN6_IS_ADDR_LOOPBACK(a) \
  (memcmp((a), &pbl_net_bsd_in6addr_loopback, sizeof(struct in6_addr)) == 0)
/** @brief Whether an IPv6 address is a group. */
#define IN6_IS_ADDR_MULTICAST(a) ((a)->s6_addr[0] == 0xFFU)
/** @brief Whether an IPv6 address is a link-local one. */
#define IN6_IS_ADDR_LINKLOCAL(a) ((a)->s6_addr[0] == 0xFEU && ((a)->s6_addr[1] & 0xC0U) == 0x80U)

/**
 * @brief Open a socket.
 *
 * @param domain @ref AF_INET or @ref AF_INET6.
 * @param type @ref SOCK_STREAM or @ref SOCK_DGRAM.
 * @param protocol 0, or the protocol of the type.
 * @return The socket, or -1 with @c errno as pbl_net_socket().
 */
static inline int socket(int domain, int type, int protocol) {
  return pbl_net_bsd_socket(domain, type, protocol);
}

/**
 * @brief Bind a socket to a local address and port, as pbl_net_bind().
 *
 * @param s Socket.
 * @param addr Local address and port.
 * @param len Length of @p addr.
 * @return 0, or -1 with @c errno.
 */
static inline int bind(int s, const struct sockaddr *addr, socklen_t len) {
  return pbl_net_bsd_bind(s, addr, len);
}

/**
 * @brief Connect a socket to a peer, as pbl_net_connect().
 *
 * A stream socket waits for the connection for as long as @ref SO_SNDTIMEO tells; one that does
 * not wait fails with @c EINPROGRESS, is ready to send once connected, and has how it went in
 * @ref SO_ERROR.
 *
 * @param s Socket.
 * @param addr Peer.
 * @param len Length of @p addr.
 * @return 0, or -1 with @c errno.
 */
static inline int connect(int s, const struct sockaddr *addr, socklen_t len) {
  return pbl_net_bsd_connect(s, addr, len);
}

/**
 * @brief Listen for connections, as pbl_net_listen().
 *
 * @param s Stream socket.
 * @param backlog Connections waiting to be accepted.
 * @return 0, or -1 with @c errno.
 */
static inline int listen(int s, int backlog) {
  return pbl_net_bsd_listen(s, backlog);
}

/**
 * @brief Accept a connection, as pbl_net_accept().
 *
 * The socket of the connection waits in its calls, whatever the listening one does, and has its
 * keepalive and @ref TCP_NODELAY options.
 *
 * @param s Listening socket.
 * @param[out] addr Peer, or NULL.
 * @param[in,out] len Room in @p addr, then the length of the address.
 * @return The socket of the connection, or -1 with @c errno.
 */
static inline int accept(int s, struct sockaddr *addr, socklen_t *len) {
  return pbl_net_bsd_accept(s, addr, len);
}

/**
 * @brief Send on a connected socket, as pbl_net_send().
 *
 * @param s Socket.
 * @param data Data.
 * @param len Length of the data.
 * @param flags @ref MSG_DONTWAIT, @ref MSG_NOSIGNAL, or 0.
 * @return Bytes sent or queued, or -1 with @c errno: @c EOPNOTSUPP for other flags.
 */
static inline ssize_t send(int s, const void *data, size_t len, int flags) {
  return pbl_net_bsd_sendto(s, data, len, flags, NULL, 0);
}

/**
 * @brief Send a datagram, as pbl_net_sendto().
 *
 * @param s Socket.
 * @param data Data.
 * @param len Length of the data.
 * @param flags As send().
 * @param to Destination, not used by a stream socket, or NULL for the peer.
 * @param to_len Length of @p to.
 * @return Bytes sent or queued, or -1 with @c errno.
 */
static inline ssize_t sendto(int s, const void *data, size_t len, int flags,
                             const struct sockaddr *to, socklen_t to_len) {
  return pbl_net_bsd_sendto(s, data, len, flags, to, to_len);
}

/**
 * @brief Receive from a socket, as pbl_net_recv().
 *
 * A datagram larger than @p buf is cut to it.
 *
 * @param s Socket.
 * @param[out] buf Data.
 * @param len Size of @p buf.
 * @param flags @ref MSG_DONTWAIT or 0.
 * @return Bytes received, 0 at the end of a stream, or -1 with @c errno: @c EOPNOTSUPP for other
 * flags.
 */
static inline ssize_t recv(int s, void *buf, size_t len, int flags) {
  return pbl_net_bsd_recvfrom(s, buf, len, flags, NULL, NULL);
}

/**
 * @brief Receive from a socket and learn who sent it, as pbl_net_recvfrom().
 *
 * @param s Socket.
 * @param[out] buf Data.
 * @param len Size of @p buf.
 * @param flags As recv().
 * @param[out] from Source of the datagram or peer of the stream, or NULL.
 * @param[in,out] from_len Room in @p from, then the length of the address.
 * @return Bytes received, 0 at the end of a stream, or -1 with @c errno.
 */
static inline ssize_t recvfrom(int s, void *buf, size_t len, int flags, struct sockaddr *from,
                               socklen_t *from_len) {
  return pbl_net_bsd_recvfrom(s, buf, len, flags, from, from_len);
}

/**
 * @brief Finish sending on a stream socket, as pbl_net_shutdown().
 *
 * @param s Socket.
 * @param how @ref SHUT_WR or @ref SHUT_RDWR; @ref SHUT_RD does nothing.
 * @return 0, or -1 with @c errno.
 */
static inline int shutdown(int s, int how) {
  return pbl_net_bsd_shutdown(s, how);
}

/**
 * @brief Get the local address and port of a socket, as pbl_net_get_local().
 *
 * @param s Socket.
 * @param[out] addr Address.
 * @param[in,out] len Room in @p addr, then the length of the address.
 * @return 0, or -1 with @c errno.
 */
static inline int getsockname(int s, struct sockaddr *addr, socklen_t *len) {
  return pbl_net_bsd_getsockname(s, addr, len);
}

/**
 * @brief Get the peer of a socket, as pbl_net_get_peer().
 *
 * @param s Socket.
 * @param[out] addr Address.
 * @param[in,out] len Room in @p addr, then the length of the address.
 * @return 0, or -1 with @c errno.
 */
static inline int getpeername(int s, struct sockaddr *addr, socklen_t *len) {
  return pbl_net_bsd_getpeername(s, addr, len);
}

/**
 * @brief Get an option of a socket.
 *
 * @param s Socket.
 * @param level @ref SOL_SOCKET, @ref IPPROTO_TCP or @ref IPPROTO_IPV6.
 * @param name Option of the level.
 * @param[out] val Value.
 * @param[in,out] len Room in @p val, then the length of the value.
 * @return 0, or -1 with @c errno: @c EBADF, @c ENOPROTOOPT for an option that is not known or
 * cannot be read, @c EINVAL without room, or @c EOPNOTSUPP for an option of another type of
 * socket.
 */
static inline int getsockopt(int s, int level, int name, void *val, socklen_t *len) {
  return pbl_net_bsd_getsockopt(s, level, name, val, len);
}

/**
 * @brief Set an option of a socket.
 *
 * @param s Socket.
 * @param level @ref SOL_SOCKET, @ref IPPROTO_IP, @ref IPPROTO_IPV6 or @ref IPPROTO_TCP.
 * @param name Option of the level.
 * @param val Value.
 * @param len Length of the value.
 * @return 0, or -1 with @c errno: @c EBADF, @c ENOPROTOOPT for an option that is not known or
 * cannot be set, @c EINVAL for a value too short or that the option does not take, @c EDOM for a
 * time too long, or what the call the option stands for fails with.
 */
static inline int setsockopt(int s, int level, int name, const void *val, socklen_t len) {
  return pbl_net_bsd_setsockopt(s, level, name, val, len);
}

/**
 * @brief Wait until any of several sockets is ready, as pbl_net_poll().
 *
 * @param fds Sockets.
 * @param n Number of @p fds, @c CONFIG_NET_SOCKETS at most.
 * @param timeout_ms How long to wait, in milliseconds; negative for ever.
 * @return Number of sockets ready, 0 if none was in time, or -1 with @c errno.
 */
static inline int poll(struct pollfd *fds, nfds_t n, int timeout_ms) {
  return pbl_net_bsd_poll(fds, n, timeout_ms);
}

/**
 * @brief Resolve a host and a service to socket addresses.
 *
 * @param host Name or address, or NULL for the loopback addresses, or any with @ref AI_PASSIVE.
 * @param service Port number as text, or NULL for none.
 * @param hints Family, socket type and flags wanted, or NULL for any.
 * @param[out] res Addresses, to give to freeaddrinfo().
 * @return 0, or an @c EAI_ error.
 */
static inline int getaddrinfo(const char *host, const char *service, const struct addrinfo *hints,
                              struct addrinfo **res) {
  return pbl_net_bsd_getaddrinfo(host, service, hints, res);
}

/**
 * @brief Free the addresses of getaddrinfo().
 *
 * @param res Addresses.
 */
static inline void freeaddrinfo(struct addrinfo *res) {
  pbl_net_bsd_freeaddrinfo(res);
}

/**
 * @brief Describe an error of getaddrinfo().
 *
 * @param err @c EAI_ error.
 * @return Text.
 */
static inline const char *gai_strerror(int err) {
  return pbl_net_bsd_gai_strerror(err);
}

/**
 * @brief Parse an address.
 *
 * @param af @ref AF_INET or @ref AF_INET6.
 * @param src Text, as pbl_net_ipv4_from_str() and pbl_net_ipv6_from_str() take.
 * @param[out] dst struct in_addr or struct in6_addr.
 * @return 1, 0 for text that is not an address, or -1 with @c errno @c EAFNOSUPPORT.
 */
static inline int inet_pton(int af, const char *src, void *dst) {
  return pbl_net_bsd_inet_pton(af, src, dst);
}

/**
 * @brief Format an address.
 *
 * @param af @ref AF_INET or @ref AF_INET6.
 * @param src struct in_addr or struct in6_addr.
 * @param[out] dst Text.
 * @param size Room in @p dst.
 * @return @p dst, or NULL with @c errno: @c EAFNOSUPPORT, or @c ENOSPC without room.
 */
static inline const char *inet_ntop(int af, const void *src, char *dst, socklen_t size) {
  return pbl_net_bsd_inet_ntop(af, src, dst, size);
}

#undef close
#undef fcntl
#undef select
/**
 * @brief Close a socket, as pbl_net_close().
 *
 * @param s Socket.
 * @return 0, or -1 with @c errno.
 */
#define close(s) pbl_net_bsd_close(s)
/**
 * @brief Get or set whether a socket waits in its calls.
 *
 * Takes the socket, then @c F_GETFL, or @c F_SETFL and the flags: @c O_NONBLOCK for calls that do
 * not wait.
 *
 * @return The flags or 0, or -1 with @c errno: @c EBADF, or @c EINVAL for another command.
 */
#define fcntl(...) pbl_net_bsd_fcntl(__VA_ARGS__)
/**
 * @brief Wait until any of several sockets is ready.
 *
 * @param n One more than the highest socket in the sets.
 * @param[in,out] readfds Sockets to receive from, then those ready, or NULL.
 * @param[in,out] writefds Sockets to send on, then those ready, or NULL.
 * @param[in,out] exceptfds Emptied, or NULL.
 * @param timeout How long to wait, or NULL for ever.
 * @return Number of sockets ready, 0 if none was in time, or -1 with @c errno: @c EBADF for one
 * that is not a socket.
 */
#define select(n, readfds, writefds, exceptfds, timeout) \
  pbl_net_bsd_select(n, readfds, writefds, exceptfds, timeout)

/** @} */
