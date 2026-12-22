/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/net/net.h>

/**
 * @defgroup net_dhcp_server DHCP server
 * @ingroup net
 * @brief DHCPv4 server (RFC 2131) for the hosts of one link.
 *
 * Leases addresses of the interface's prefix to the hosts that ask on it, as an access point does
 * to its stations. A host keeps its address across requests while its lease runs, and gets it
 * back after a release as long as nobody else took it. The server answers only on its link: it
 * takes no relayed requests. It runs in the stack, takes the datagrams to port 67 of its
 * interface, and needs an address set on it, whose prefix has those leased: it is silent while
 * that is not so.
 *
 * @code{.c}
 * pbl_net_set_ipv4(1, &(struct pbl_net_ipv4_addr){{192, 168, 4, 1}}, 24, nullptr);
 * pbl_net_dhcp_server_start(1, &(struct pbl_net_dhcp_server_params){.router = true});
 * @endcode
 * @{
 */

/** @brief Options of the server. */
struct pbl_net_dhcp_server_params {
  /** First address leased, or 0.0.0.0 for the one after the interface's. */
  struct pbl_net_ipv4_addr first;
  /** Addresses leased from the first on, or 0 for @c CONFIG_NET_DHCP_SERVER_LEASES. */
  size_t count;
  /** Length of a lease, in seconds, or 0 for an hour. */
  uint32_t lease_s;
  /** Whether the hosts are told to route through the interface's address. */
  bool router;
  /** Whether the hosts are told to resolve names with the interface's address. */
  bool dns;
};

/** @brief A lease. */
struct pbl_net_dhcp_lease {
  /** Hardware address of the host. */
  uint8_t mac[6];
  /** Address leased. */
  struct pbl_net_ipv4_addr addr;
  /** Seconds left. */
  uint32_t left_s;
};

/**
 * @brief Start the DHCP server on an interface.
 *
 * @param ifindex Interface.
 * @param params Options.
 * @return 0, @c -EINVAL for addresses outside the interface's prefix or more than
 *         @c CONFIG_NET_DHCP_SERVER_LEASES of them, @c -EADDRNOTAVAIL without an address set on
 *         the interface, @c -EALREADY if one runs, @c -ENODEV without such an interface, or
 *         @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_dhcp_server_start(int ifindex, const struct pbl_net_dhcp_server_params *params);

/**
 * @brief Stop the DHCP server, forgetting its leases.
 *
 * @return 0, @c -EALREADY if none runs, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_dhcp_server_stop(void);

/**
 * @brief Get the leases of the DHCP server that run.
 *
 * @param[out] leases Leases.
 * @param max Room in @p leases.
 * @return Number of leases, which may be above @p max.
 */
size_t pbl_net_dhcp_server_get_leases(struct pbl_net_dhcp_lease *leases, size_t max);

/** @} */
