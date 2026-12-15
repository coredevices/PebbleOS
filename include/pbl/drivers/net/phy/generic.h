/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/net/mdio.h>
#include <pbl/drivers/net/phy.h>

/**
 * @defgroup drivers_net_phy_generic Generic Ethernet PHY
 * @ingroup drivers_net_phy
 * @brief Ethernet PHY driven through the IEEE 802.3 clause 22 registers alone.
 *
 * Takes 10BASE-T and 100BASE-TX links negotiated by auto-negotiation; a link partner with
 * auto-negotiation off is seen as no link.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_net_phy_generic_state {
  uint32_t caps;
};
/** @endcond */

/** @brief Generic Ethernet PHY. */
struct pbl_net_phy_generic {
  /** Ethernet PHY, child of the MDIO bus. */
  struct pbl_net_phy phy;
  /** Driver state. */
  struct pbl_net_phy_generic_state *state;
  /** MDIO bus. */
  const struct pbl_mdio *mdio;
  /** Address on the bus. */
  uint8_t addr;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_net_phy_ops pbl_net_phy_generic_ops;
/** @endcond */

/**
 * @brief Define a generic Ethernet PHY.
 *
 * @param sym Symbol of the PHY.
 * @param _mdio MDIO bus.
 * @param _addr Address on the bus.
 */
#define PBL_NET_PHY_GENERIC_DEFINE(sym, _mdio, _addr)                                 \
  PBL_NET_PHY_STATE_DEFINE(sym);                                                      \
  static struct pbl_net_phy_generic_state sym##_generic_state;                        \
  PBL_DEVICE_INSTANCE(sym, struct pbl_net_phy_generic, struct pbl_net_phy, phy) = {   \
    .phy = PBL_NET_PHY_INIT(sym, "net_phy", &(_mdio)->dev, &pbl_net_phy_generic_ops), \
    .state = &sym##_generic_state,                                                    \
    .mdio = (_mdio),                                                                  \
    .addr = (_addr),                                                                  \
  }

/** @} */
