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
 * The stack runs on a thread of its own, over the board's Ethernet controllers: pbl_net_init()
 * starts it with an interface for each, up to @c CONFIG_NET_IFACES of them, which comes up with
 * its link. Interfaces have an index, from 1 on in the order of the controllers, and a name,
 * @c eth0 for the first. Addresses are kept as bytes in network order. A build without Ethernet
 * has only the interfaces of the other links enabled.
 *
 * With @c CONFIG_NET_LOOPBACK the last interface is the loopback one, @c lo, whose addresses are
 * 127.0.0.1 and ::1. What the device sends to those, to any other address of 127.0.0.0/8 or to the
 * address of any of its interfaces, comes back in without leaving it. Its configuration is fixed.
 *
 * IPv4 is configured by the caller, statically or with DHCP. IPv6 configures itself whenever the
 * link comes up: a link-local address, then one per prefix routers advertise, each checked for
 * duplicates first.
 *
 * The device is a host with several links, not a router: a packet leaves by the interface on
 * whose network its destination is, else by the one with a gateway or a router and the lowest
 * metric, and nothing is forwarded from one interface to another.
 *
 * @code{.c}
 * const struct pbl_net_ipv4_config cfg = {
 *   .addr = {{192, 168, 1, 2}},
 *   .prefix_len = 24,
 *   .gateway = {{192, 168, 1, 1}},
 * };
 *
 * ret = pbl_net_init();
 * ret = pbl_net_set_ipv4(pbl_net_if_by_name("eth0"), &cfg);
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

/** @brief Room for the name of an interface, with its terminating NUL. */
#define PBL_NET_IF_NAME_LEN 8U

/** @brief Metric of an interface unless set. */
#define PBL_NET_METRIC_DEFAULT 100U

/** @brief What an interface is. */
struct pbl_net_if_info {
  /** Name. */
  char name[PBL_NET_IF_NAME_LEN];
  /** Link address. */
  uint8_t mac[6];
  /** Largest packet of the link. */
  uint16_t mtu;
  /** Preference among the interfaces with a gateway or a router: the lowest wins. */
  uint16_t metric;
  /** Whether the link is up. */
  bool link_up;
};

/** @brief What changed on an interface. */
enum pbl_net_event {
  /** The link came up or went down. */
  PBL_NET_EVENT_LINK = 1U << 0,
  /** The IPv4 configuration was set, changed or cleared. */
  PBL_NET_EVENT_IPV4 = 1U << 1,
  /** An IPv6 address became usable, or one went. */
  PBL_NET_EVENT_IPV6 = 1U << 2,
  /** The state of a Wi-Fi station changed, or it failed to join its network. */
  PBL_NET_EVENT_WIFI = 1U << 3,
};

/**
 * @brief Called when something changed on an interface.
 *
 * Runs on the network thread, and may call the API. Changes that follow each other closely come
 * as one call: the state is what the getters say.
 *
 * @param ifindex Interface.
 * @param events What changed, @ref pbl_net_event values ORed.
 * @param arg Argument of the subscription.
 */
typedef void (*pbl_net_event_cb_t)(int ifindex, uint32_t events, void *arg);

/** @brief Subscription to the events of the interfaces, kept by the caller while subscribed. */
struct pbl_net_event_sub {
  /** Called on events. */
  pbl_net_event_cb_t cb;
  /** Argument of @p cb. */
  void *arg;
  /** @cond INTERNAL_HIDDEN */
  struct pbl_net_event_sub *next;
  /** @endcond */
};

/** @brief IPv4 configuration of an interface. */
struct pbl_net_ipv4_config {
  /** Address. */
  struct pbl_net_ipv4_addr addr;
  /** Length of the network prefix, 1 to 30. */
  uint8_t prefix_len;
  /** Default gateway, or 0.0.0.0 without one. */
  struct pbl_net_ipv4_addr gateway;
};

/** @brief Counters of an interface. */
struct pbl_net_stats {
  /** Frames received and dropped: malformed, unwanted, or without a free buffer. */
  uint32_t rx_dropped;
  /** Packets to send dropped: without a free buffer, a route or a neighbor. */
  uint32_t tx_dropped;
  /** Hosts found using our IPv4 address, or the one we checked to take. */
  uint32_t arp_conflicts;
  /** IPv6 addresses found in use by another host. */
  uint32_t dad_failures;
  /** Path MTUs lowered by routers' errors. */
  uint32_t pmtu_updates;
};

/**
 * @brief Start the stack on the board's Ethernet controllers and the other links enabled.
 *
 * @return 0, @c -EALREADY if started, @c -ENODEV without any interface, or another negative
 * errno, as without a random number generator.
 */
int pbl_net_init(void);

/**
 * @brief Find an interface by its name.
 *
 * @param name Name, as @c eth0.
 * @return Its index, or @c -ENODEV without such an interface.
 */
int pbl_net_if_by_name(const char *name);

/**
 * @brief Go through the interfaces.
 *
 * @param ifindex 0 for the first interface, or an interface for the one after it.
 * @return The index of the interface, or 0 after the last.
 */
int pbl_net_if_next(int ifindex);

/**
 * @brief Get what an interface is.
 *
 * @param ifindex Interface.
 * @param[out] info Name, link address, MTU, metric and link state.
 * @return 0, or @c -ENODEV without such an interface.
 */
int pbl_net_if_get_info(int ifindex, struct pbl_net_if_info *info);

/**
 * @brief Set the metric of an interface.
 *
 * Among the interfaces with a gateway or a router whose links are up, packets to destinations on
 * no network of theirs leave by the one with the lowest metric.
 *
 * @param ifindex Interface.
 * @param metric Metric, @ref PBL_NET_METRIC_DEFAULT unless set.
 * @return 0, or @c -ENODEV without such an interface.
 */
int pbl_net_if_set_metric(int ifindex, uint16_t metric);

/**
 * @brief Get the events of the interfaces.
 *
 * @param sub Subscription, with its callback and argument set, kept until unsubscribed.
 */
void pbl_net_subscribe(struct pbl_net_event_sub *sub);

/**
 * @brief Stop getting events.
 *
 * Returns once a call of the callback in progress on another thread has returned, after which
 * @p sub may be freed: it may be called from the callback, but not with a lock the callback takes.
 *
 * @param sub Subscription given to pbl_net_subscribe().
 */
void pbl_net_unsubscribe(struct pbl_net_event_sub *sub);

/**
 * @brief Set the IPv4 configuration of an interface.
 *
 * It replaces the link-local address the stack takes while the interface has no other.
 *
 * @param ifindex Interface.
 * @param cfg Configuration.
 * @return 0, @c -EINVAL for an address that cannot be a host's, a prefix out of range or a gateway
 * off the network, @c -ENODEV without such an interface, @c -EOPNOTSUPP for the loopback and PPP
 * ones, or
 * @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_set_ipv4(int ifindex, const struct pbl_net_ipv4_config *cfg);

/**
 * @brief Clear the IPv4 configuration of an interface, stopping DHCP.
 *
 * The stack then takes a link-local address again.
 *
 * @param ifindex Interface.
 * @return 0, @c -ENODEV without such an interface, @c -EOPNOTSUPP for the loopback and PPP ones, or
 * @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_clear_ipv4(int ifindex);

/**
 * @brief Configure IPv4 on an interface with DHCP.
 *
 * The address, prefix, gateway and DNS servers come from a DHCP server (RFC 2131), the address
 * once nobody else on the link answers for it (RFC 5227), and the lease is renewed as it runs.
 * The configuration is taken again whenever the link comes up. It replaces an address set. While
 * no lease comes, a link-local address is kept, or taken after 5 s, until one does (RFC 3927).
 * pbl_net_set_ipv4(), pbl_net_clear_ipv4() and pbl_net_dhcp_stop() stop it.
 *
 * @param ifindex Interface.
 * @return 0, @c -ENODEV without such an interface, @c -EOPNOTSUPP for the loopback and PPP ones, or
 * @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_dhcp_start(int ifindex);

/**
 * @brief Stop DHCP on an interface, releasing the address it configured.
 *
 * The stack then takes a link-local address again.
 *
 * @param ifindex Interface.
 * @return 0, @c -ENODEV without such an interface, @c -EOPNOTSUPP for the loopback and PPP ones, or
 * @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_dhcp_stop(int ifindex);

/**
 * @brief Get the IPv4 configuration of an interface.
 *
 * Without one set, it is the link-local address the stack took, in 169.254.0.0/16, once checked
 * for conflicts on the link.
 *
 * @param ifindex Interface.
 * @param[out] cfg Configuration.
 * @return 0, @c -EADDRNOTAVAIL without one, or @c -ENODEV without such an interface.
 */
int pbl_net_get_ipv4(int ifindex, struct pbl_net_ipv4_config *cfg);

/**
 * @brief Get the IPv6 addresses of an interface.
 *
 * Only addresses checked for duplicates are given: the link-local one first, then those from
 * router advertisements.
 *
 * @param ifindex Interface.
 * @param[out] addrs Addresses.
 * @param max Room in @p addrs.
 * @return Number of addresses written, none without such an interface.
 */
size_t pbl_net_get_ipv6(int ifindex, struct pbl_net_ipv6_addr *addrs, size_t max);

/**
 * @brief Get the counters of an interface.
 *
 * @param ifindex Interface.
 * @param[out] stats Counters.
 * @return 0, or @c -ENODEV without such an interface.
 */
int pbl_net_get_stats(int ifindex, struct pbl_net_stats *stats);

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
