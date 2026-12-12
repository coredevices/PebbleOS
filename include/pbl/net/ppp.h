/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/uart.h>

/**
 * @defgroup net_ppp PPP link
 * @ingroup net
 * @brief An interface over a serial port, to one peer that gives it its addresses (RFC 1661).
 *
 * The interface, @c ppp0, is there from the start, its link down. Once started, the stack
 * establishes the link with the peer, a modem in data mode or a host, says who it is if the peer
 * asks, with PAP, or with CHAP (MD5) with @c CONFIG_NET_PPP_CHAP, and takes from it an IPv4 address
 * and DNS servers, and an IPv6 link-local address, on which routers are then found as on any other
 * link. The link shows up when it is established; addresses come after, each with its event. A link
 * that fails or that the peer ends is established again after a few seconds, until stopped.
 * Bringing a modem to data mode is up to the caller, before starting.
 *
 * Received bytes wait in a ring of @c CONFIG_NET_PPP_RX_RING_SIZE for the network thread. When it
 * fills, the port is stopped until there is room: with flow control the peer is held back, and
 * without it the frame is lost.
 *
 * @code{.c}
 * static const struct pbl_net_ppp_config cfg = {
 *   .uart = MODEM_UART,
 *   .user = "user",
 *   .password = "secret",
 * };
 *
 * ret = pbl_net_ppp_start(&cfg);
 * @endcode
 * @{
 */

/** @brief How the link is established. */
struct pbl_net_ppp_config {
  /** Port, configured, that nothing else uses while the link runs. */
  const struct pbl_uart *uart;
  /** User name for a peer that asks for one, of up to 255 characters, or none. */
  const char *user;
  /** Password, of up to 255 characters, or none; only with a user name. */
  const char *password;
};

/**
 * @brief Start the link.
 *
 * @param cfg Configuration, kept with its strings until pbl_net_ppp_stop().
 * @return 0, @c -EINVAL for a bad configuration, @c -EALREADY if started, @c -ENODEV without an
 * interface left for it at start, @c -ENETDOWN without the stack, or an error of the port.
 */
int pbl_net_ppp_start(const struct pbl_net_ppp_config *cfg);

/**
 * @brief End the link, and release the port.
 *
 * The peer is told, without waiting for its answer.
 *
 * @return 0, @c -EALREADY if not started, or @c -ENETDOWN without the stack.
 */
int pbl_net_ppp_stop(void);

/** @} */
