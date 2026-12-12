/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup net_mdns Multicast DNS
 * @ingroup net
 * @brief Multicast DNS responder (RFC 6762), with DNS-SD services (RFC 6763).
 *
 * Answers on one interface for a host name under @c .local, with the IPv4 address and the usable
 * IPv6 addresses of that interface, and for the services added, which DNS-SD browsers then find.
 * The responder runs in the stack: it probes its names before taking them, renaming them on a
 * conflict (@c host-2, @c "Name (2)"), announces its records, answers queries over both families,
 * and says goodbye when stopped. It joins two multicast groups, out of @c CONFIG_NET_MCAST_GROUPS,
 * and takes the datagrams to port 5353 while it runs.
 *
 * @code{.c}
 * static const char *const txt[] = {"path=/"};
 * static const struct pbl_net_mdns_service http = {
 *   .instance = "My device",
 *   .type = "_http._tcp",
 *   .port = 80,
 *   .txt = txt,
 *   .n_txt = 1,
 * };
 *
 * pbl_net_mdns_start(1, "mydevice");
 * pbl_net_mdns_add_service(&http);
 * @endcode
 * @{
 */

/** @brief A service advertised with DNS-SD. */
struct pbl_net_mdns_service {
  /** Instance name, one label of UTF-8 that may hold spaces and dots, up to 63 bytes. */
  const char *instance;
  /** Service type and protocol, as @c _http._tcp. */
  const char *type;
  /** Port of the service. */
  uint16_t port;
  /** TXT strings, as @c key=value, each up to 255 bytes; none gives an empty TXT record. */
  const char *const *txt;
  /** Number of @ref txt strings. */
  size_t n_txt;
};

/**
 * @brief Start the responder on an interface.
 *
 * @param ifindex Interface it answers on.
 * @param host Host name, one label of letters, digits and hyphens, up to 63 characters, without
 * @c .local.
 * @return 0, @c -EINVAL for a bad name, @c -EALREADY if running, @c -ENODEV without such an
 * interface, the loopback one not being one, @c -ENOBUFS without two multicast groups free on it,
 * or @c -ENETDOWN before pbl_net_init().
 */
int pbl_net_mdns_start(int ifindex, const char *host);

/**
 * @brief Stop the responder, saying goodbye to the records it announced.
 *
 * @return 0, @c -EALREADY if not running, or @c -ENETDOWN.
 */
int pbl_net_mdns_stop(void);

/**
 * @brief Advertise a service.
 *
 * Services can be added before or after the responder starts, and stay added across stops.
 *
 * @param svc Service, kept by pointer until removed.
 * @return 0, @c -EINVAL for a bad instance name, type or TXT strings, @c -EALREADY for a service
 * added already, @c -ENOBUFS with @c CONFIG_NET_MDNS_SERVICES added already, or @c -ENETDOWN.
 */
int pbl_net_mdns_add_service(const struct pbl_net_mdns_service *svc);

/**
 * @brief Stop advertising a service, saying goodbye to its records.
 *
 * @param svc Service, as added.
 * @return 0, @c -ENOENT for a service not added, or @c -ENETDOWN.
 */
int pbl_net_mdns_remove_service(const struct pbl_net_mdns_service *svc);

/**
 * @brief Get the host name in use, which a conflict may have changed.
 *
 * @param[out] buf Buffer for the name, without @c .local.
 * @param len Size of @p buf.
 * @return 0, @c -EALREADY if not running, @c -ENOSPC for a buffer too small, or @c -ENETDOWN.
 */
int pbl_net_mdns_get_host(char *buf, size_t len);

/** @} */
