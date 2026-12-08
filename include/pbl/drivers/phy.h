/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_phy PHY
 * @ingroup drivers
 * @brief PHY class.
 *
 * A PHY is the transceiver of a controller, as the USB PHY of a USB controller. The controller
 * takes it from its devicetree `phys` property, powers it on before using the bus and off after.
 *
 * A USB PHY that senses VBUS reports it: pbl_phy_vbus_present() tells whether it is there, and
 * the listeners added with pbl_phy_add_listener() hear it come and go, from thread context.
 *
 * @code{.c}
 * ret = pbl_phy_power_on(phy);
 * ...
 * ret = pbl_phy_power_off(phy);
 * @endcode
 *
 * A PHY may be absent, @c nullptr, for a controller whose PHY is optional: powering it on and off
 * do nothing and return 0, and it does not sense VBUS.
 * @{
 */

struct pbl_phy;

/** @brief PHY listener. */
struct pbl_phy_listener {
  /** VBUS came or went; pbl_phy_vbus_present() tells which. */
  void (*vbus_changed)(const struct pbl_phy *phy, struct pbl_phy_listener *listener);
  /** @cond INTERNAL_HIDDEN */
  struct pbl_phy_listener *next;
  /** @endcond */
};

/**
 * @brief Power a PHY on.
 *
 * @param phy PHY.
 * @return 0 or a negative errno.
 */
int pbl_phy_power_on(const struct pbl_phy *phy);

/**
 * @brief Power a PHY off.
 *
 * @param phy PHY.
 * @return 0 or a negative errno.
 */
int pbl_phy_power_off(const struct pbl_phy *phy);

/**
 * @brief Check whether VBUS is present.
 *
 * @param phy PHY.
 * @param[out] present True while VBUS is present.
 * @return 0, @c -ENOTSUP if the PHY is absent or does not sense VBUS, or another negative errno.
 */
int pbl_phy_vbus_present(const struct pbl_phy *phy, bool *present);

/**
 * @brief Add a listener to a PHY.
 *
 * @param phy PHY.
 * @param listener Listener, not added yet, which stays in use.
 */
void pbl_phy_add_listener(const struct pbl_phy *phy, struct pbl_phy_listener *listener);

/** @} */
