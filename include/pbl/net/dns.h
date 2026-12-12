/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>

#include <pbl/kernel/types.h>
#include <pbl/net/socket.h>

/**
 * @defgroup net_dns Name resolution
 * @ingroup net
 * @brief Addresses of names, from DNS servers.
 *
 * The servers are those set with pbl_net_set_dns(), then those DHCP gives, then those routers
 * advertise (RFC 8106), each kept as long as it was given for. A name is resolved over UDP,
 * asking each server in turn, twice at most, on a socket of its own for each query: one of
 * @c CONFIG_NET_UDP_SOCKETS has to be free. Answers are kept for as long as their records say, an
 * hour at most, in a cache of @c CONFIG_NET_DNS_CACHE names.
 *
 * @code{.c}
 * struct pbl_net_sockaddr addrs[4];
 * int n = pbl_net_resolve("example.com", PBL_NET_IPV6, addrs, 4, PBL_SEC(5));
 * @endcode
 * @{
 */

/**
 * @brief Set the DNS servers, ahead of those configured by the network.
 *
 * @param servers Server addresses; their ports are taken as 53.
 * @param n Number of servers, 0 to clear them.
 * @return 0, @c -EINVAL for an address of no family, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_set_dns(const struct pbl_net_sockaddr *servers, size_t n);

/**
 * @brief Get the DNS servers in use, in the order they are asked.
 *
 * @param[out] servers Server addresses.
 * @param max Room in @p servers.
 * @return Number of servers written.
 */
size_t pbl_net_get_dns(struct pbl_net_sockaddr *servers, size_t max);

/**
 * @brief Resolve a name to addresses of a family.
 *
 * @param name Name, as dot-separated labels.
 * @param family @ref pbl_net_family of the addresses: A records for IPv4, AAAA for IPv6.
 * @param[out] addrs Addresses, with port 0.
 * @param max Room in @p addrs.
 * @param timeout How long to try.
 * @return Number of addresses written, @c -EINVAL for a name that cannot be or an unknown family,
 * @c -ENOENT for a name that does not exist or has no address of the family, @c -ENETUNREACH
 * without a server, @c -EMFILE without a free UDP socket, @c -ETIMEDOUT without an answer in time,
 * @c -EAGAIN for servers failing, or
 * @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_resolve(const char *name, enum pbl_net_family family, struct pbl_net_sockaddr *addrs,
                    size_t max, pbl_timeout_t timeout);

/** @} */
