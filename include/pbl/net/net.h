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
 * IPv4 is configured by the caller, statically or with DHCP. IPv6 configures itself whenever the
 * link comes up: a link-local address, then one per prefix routers advertise, each checked for
 * duplicates first.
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

/** @brief Room for an IPv4 address as text, with its terminating NUL. */
#define PBL_NET_IPV4_STR_LEN 16U

/** @brief Room for an IPv6 address as text, with its terminating NUL. */
#define PBL_NET_IPV6_STR_LEN 40U

/** @brief IPv4 configuration of the interface. */
struct pbl_net_ipv4_config {
  /** Address. */
  struct pbl_net_ipv4_addr addr;
  /** Length of the network prefix, 1 to 30. */
  uint8_t prefix_len;
  /** Default gateway, or 0.0.0.0 without one. */
  struct pbl_net_ipv4_addr gateway;
};

/** @brief Counters of the interface. */
struct pbl_net_stats {
  /** Frames received and dropped: malformed, unwanted, or without a free buffer. */
  uint32_t rx_dropped;
  /** Packets to send dropped: without a free buffer, a route or a neighbor. */
  uint32_t tx_dropped;
  /** Hosts found using our IPv4 address, or the one we checked to take. */
  uint32_t arp_conflicts;
  /** IPv6 addresses found in use by another host. */
  uint32_t dad_failures;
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
 * @brief Clear the IPv4 configuration of the interface, stopping DHCP.
 *
 * The stack then takes a link-local address again.
 *
 * @return 0, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_clear_ipv4(void);

/**
 * @brief Configure IPv4 with DHCP.
 *
 * The address, prefix, gateway and DNS servers come from a DHCP server (RFC 2131), the address
 * once nobody else on the link answers for it (RFC 5227), and the lease is renewed as it runs.
 * The configuration is taken again whenever the link comes up. It replaces an address set. While
 * no lease comes, a link-local address is kept, or taken after 5 s, until one does (RFC 3927).
 * pbl_net_set_ipv4(), pbl_net_clear_ipv4() and pbl_net_dhcp_stop() stop it.
 *
 * @return 0, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_dhcp_start(void);

/**
 * @brief Stop DHCP, releasing the address it configured.
 *
 * The stack then takes a link-local address again.
 *
 * @return 0, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_dhcp_stop(void);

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

/**
 * @brief Get the counters of the interface.
 *
 * @param[out] stats Counters, zero before pbl_net_init().
 */
void pbl_net_get_stats(struct pbl_net_stats *stats);

/**
 * @brief Called with the outcome of an echo request.
 *
 * Runs on the network thread.
 *
 * @param result 0 on the reply, or @c -ETIMEDOUT without one.
 * @param rtt_ms Round-trip time, in milliseconds with the resolution of a tick, on the reply.
 * @param arg Argument given with the request.
 */
typedef void (*pbl_net_ping_cb_t)(int result, uint32_t rtt_ms, void *arg);

/**
 * @brief Send an ICMP echo request.
 *
 * One request at a time awaits its reply; @p cb is called once, on the reply or after
 * @p timeout_ms without one.
 *
 * @param dst Destination.
 * @param len Bytes of data in the request.
 * @param timeout_ms Time to wait for the reply.
 * @param cb Called with the outcome.
 * @param arg Argument of @p cb.
 * @return 0 once sent, @c -EBUSY while another request awaits its reply, @c -EMSGSIZE for data
 * too large for a packet, @c -EADDRNOTAVAIL without an address to send from, @c -ENETUNREACH
 * without a route, or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_ping_ipv4(const struct pbl_net_ipv4_addr *dst, size_t len, uint32_t timeout_ms,
                      pbl_net_ping_cb_t cb, void *arg);

/**
 * @brief Send an ICMPv6 echo request.
 *
 * As pbl_net_ping_ipv4().
 */
int pbl_net_ping_ipv6(const struct pbl_net_ipv6_addr *dst, size_t len, uint32_t timeout_ms,
                      pbl_net_ping_cb_t cb, void *arg);

/**
 * @brief Parse an IPv4 address in dotted decimal.
 *
 * @param s Four parts of 0 to 255, without leading zeros, as in @c 192.0.2.1.
 * @param[out] a Address, left as it is on an error.
 * @return 0, or @c -EINVAL for text that is not an address.
 */
int pbl_net_ipv4_from_str(const char *s, struct pbl_net_ipv4_addr *a);

/**
 * @brief Parse an IPv6 address (RFC 4291).
 *
 * @param s Eight groups of up to four hex digits, a run of zero groups shortened to @c :: once at
 * most, as in @c 2001:db8::1. Embedded IPv4 and zones are not taken.
 * @param[out] a Address, left as it is on an error.
 * @return 0, or @c -EINVAL for text that is not an address.
 */
int pbl_net_ipv6_from_str(const char *s, struct pbl_net_ipv6_addr *a);

/**
 * @brief Format an IPv4 address in dotted decimal.
 *
 * @param a Address.
 * @param[out] buf Text.
 */
void pbl_net_ipv4_to_str(const struct pbl_net_ipv4_addr *a, char buf[PBL_NET_IPV4_STR_LEN]);

/**
 * @brief Format an IPv6 address, in lower case with the longest run of zero groups shortened
 * (RFC 5952).
 *
 * @param a Address.
 * @param[out] buf Text.
 */
void pbl_net_ipv6_to_str(const struct pbl_net_ipv6_addr *a, char buf[PBL_NET_IPV6_STR_LEN]);

/** @} */
