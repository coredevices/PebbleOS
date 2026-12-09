/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/net/ethernet.h>

/**
 * @defgroup drivers_ethernet_tap TAP
 * @ingroup drivers_ethernet
 * @brief @ref drivers_ethernet controller of a native build, on a Linux TAP interface.
 *
 * The interface is given with the @c -e option and must exist, created for instance with
 * <tt>ip tuntap add tap0 mode tap user $USER</tt>. The link is up while it is attached. The MAC
 * address is locally administered, derived from the interface name, so instances on different
 * interfaces differ. Received frames are filtered as a controller would.
 *
 * @c CONFIG_ETH_TAP_COUNT gives a second controller, on the interface of a second @c -e.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_eth pbl_eth_tap;
extern const struct pbl_eth pbl_eth_tap_1;
/** @endcond */

/** @brief The TAP Ethernet controller. */
#define TAP_ETH (&pbl_eth_tap)

/** @brief The second TAP Ethernet controller, with @c CONFIG_ETH_TAP_COUNT of 2. */
#define TAP_ETH_1 (&pbl_eth_tap_1)

/** @} */
