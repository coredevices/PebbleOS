/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/device.h>
#include <pbl/drivers/phy.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_phy_driver PHY drivers
 * @ingroup drivers_phy
 * @brief Interface for PHY drivers.
 *
 * A driver embeds a struct pbl_phy in its instance, sets it up with PBL_PHY_STATE_DEFINE() and
 * PBL_PHY_INIT(), and implements the struct pbl_phy_ops the class calls.
 * @{
 */

/** @brief PHY driver operations, called with the device lock held. */
struct pbl_phy_ops {
  /** Optional. Set the PHY up, powered off. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_phy *phy);
  /** Power the PHY on. Returns 0 or a negative errno. */
  int (*power_on)(const struct pbl_phy *phy);
  /** Power the PHY off. Returns 0 or a negative errno. */
  int (*power_off)(const struct pbl_phy *phy);
  /** Optional, for a PHY that senses VBUS. Returns 0 or a negative errno. */
  int (*vbus_present)(const struct pbl_phy *phy, bool *present);
};

/** @brief PHY runtime state. */
struct pbl_phy_state {
  /** Device lock. */
  struct pbl_mutex lock;
  /** Listeners. */
  struct pbl_phy_listener *listeners;
};

/** @brief PHY. */
struct pbl_phy {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_phy_ops *ops;
  /** Runtime state. */
  struct pbl_phy_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_phy_class;

int pbl_phy_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of a PHY.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_PHY_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_phy_state sym##_phy_state = {.lock = PBL_MUTEX_INITIALIZER}

/**
 * @brief Initialize a struct pbl_phy.
 *
 * @param sym Symbol of the instance, as passed to PBL_PHY_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_PHY_INIT(sym, _name, _parent, _ops)                                          \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_phy_dev_init, _parent, &pbl_phy_class), \
    .ops = (_ops),                                                                       \
    .state = &sym##_phy_state,                                                           \
  }

/**
 * @brief Report VBUS coming or going to the listeners, from thread context.
 *
 * @param phy PHY.
 */
void pbl_phy_report_vbus_changed(const struct pbl_phy *phy);

/** @} */
