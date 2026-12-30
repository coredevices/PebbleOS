/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/kernel/types.h>
#include <pbl/net/socket.h>

/**
 * @defgroup net_sntp Time from NTP servers
 * @ingroup net
 * @brief The time an NTP server tells, asked as an SNTP client (RFC 4330, RFC 5905).
 *
 * A query goes over UDP, on a socket of its own: one of @c CONFIG_NET_UDP_SOCKETS has to be free.
 * An answer is taken only if it repeats a random value sent with the query, comes from a server
 * synchronized to a reference, and has a bounded root distance. The time it tells is corrected for
 * half the round trip. Setting the wall clock from it is up to the caller:
 *
 * @code{.c}
 * struct pbl_net_sntp_time t;
 *
 * if (pbl_net_sntp_query(&server, &t, PBL_SEC(5)) == 0) {
 *   pbl_realtime_set((time_t)((t.utc_ms + pbl_uptime_ms() - t.uptime_ms) / 1000U));
 * }
 * @endcode
 * @{
 */

/** NTP's port */
#define PBL_NET_SNTP_PORT 123U

/** The time an NTP server told */
struct pbl_net_sntp_time {
  /** UTC time in milliseconds since the epoch, when the answer came */
  uint64_t utc_ms;
  /** Uptime in milliseconds when the answer came, as pbl_uptime_ms() counts it */
  uint64_t uptime_ms;
  /** Round trip to the server in milliseconds, without the time it took to answer */
  uint32_t delay_ms;
};

/**
 * @brief Ask an NTP server for the time.
 *
 * @param server Server address, with port 0 for @ref PBL_NET_SNTP_PORT.
 * @param[out] time The time it told.
 * @param timeout How long to wait for the answer.
 * @return 0, @c -EINVAL for an address of no family, @c -ETIMEDOUT without an answer in time,
 * @c -ECONNREFUSED if the server refused to answer (a kiss-o'-death), @c -EAGAIN if it is not
 * synchronized, or an error of pbl_net_socket(), pbl_net_connect() or pbl_net_send().
 */
int pbl_net_sntp_query(const struct pbl_net_sockaddr *server, struct pbl_net_sntp_time *time,
                       pbl_timeout_t timeout);

/** @} */
