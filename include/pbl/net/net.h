/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup net Networking
 * @ingroup subsys
 * @brief The TCP/IP stack.
 *
 * The stack runs on a thread of its own, over the board's Ethernet controller. pbl_net_init()
 * starts it; the interface comes up with the link. Addresses are kept as bytes in network order.
 *
 * IPv4 is configured by the caller. IPv6 configures itself whenever the link comes up: a
 * link-local address, then one per prefix routers advertise, each checked for duplicates first.
 *
 * @code{.c}
 * const struct pbl_net_ipv4_config cfg = {
 *   .addr = {{192, 168, 1, 2}},
 *   .prefix_len = 24,
 *   .gateway = {{192, 168, 1, 1}},
 * };
 *
 * ret = pbl_net_init();
 * ret = pbl_net_set_ipv4(&cfg);
 * @endcode
 * @{
 */

/** @brief IPv4 address, in network order. */
struct pbl_net_ipv4_addr {
  /** Bytes. */
  uint8_t b[4];
};

/** @brief IPv6 address, in network order. */
struct pbl_net_ipv6_addr {
  /** Bytes. */
  uint8_t b[16];
};

/** @brief IPv4 configuration of the interface. */
struct pbl_net_ipv4_config {
  /** Address. */
  struct pbl_net_ipv4_addr addr;
  /** Length of the network prefix, 1 to 30. */
  uint8_t prefix_len;
  /** Default gateway, or 0.0.0.0 without one. */
  struct pbl_net_ipv4_addr gateway;
};

/**
 * @brief Start the stack on the board's Ethernet controller.
 *
 * @return 0, @c -EALREADY if started, @c -ENODEV without a controller, or another negative errno,
 * as without a random number generator.
 */
int pbl_net_init(void);

/**
 * @brief Set the IPv4 configuration of the interface.
 *
 * It replaces the link-local address the stack takes while the interface has no other.
 *
 * @param cfg Configuration.
 * @return 0, @c -EINVAL for an address that cannot be a host's, a prefix out of range or a gateway
 * off the network, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_set_ipv4(const struct pbl_net_ipv4_config *cfg);

/**
 * @brief Clear the IPv4 configuration of the interface.
 *
 * The stack then takes a link-local address again.
 *
 * @return 0, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_clear_ipv4(void);

/**
 * @brief Get the IPv4 configuration of the interface.
 *
 * Without one set, it is the link-local address the stack took, in 169.254.0.0/16, once checked
 * for conflicts on the link.
 *
 * @param[out] cfg Configuration.
 * @return 0, or @c -EADDRNOTAVAIL without one.
 */
int pbl_net_get_ipv4(struct pbl_net_ipv4_config *cfg);

/**
 * @brief Get the IPv6 addresses of the interface.
 *
 * Only addresses checked for duplicates are given: the link-local one first, then those from
 * router advertisements.
 *
 * @param[out] addrs Addresses.
 * @param max Room in @p addrs.
 * @return Number of addresses written.
 */
size_t pbl_net_get_ipv6(struct pbl_net_ipv6_addr *addrs, size_t max);

/** @} */
