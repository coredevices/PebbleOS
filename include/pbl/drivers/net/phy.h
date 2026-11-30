/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_net_phy Ethernet PHY
 * @ingroup drivers
 * @brief Ethernet PHY class.
 *
 * The transceiver between an Ethernet MAC and the wire. The MAC takes it from its devicetree
 * @c phy-handle, starts it with the link modes to advertise when its interface goes up and stops
 * it, powered down, when it goes down.
 *
 * While started, the class polls the link every second and reports it coming up or going down to
 * the listeners, from thread context, with the speed and duplex it negotiated: the MAC configures
 * itself to match. Listeners do not start or stop the PHY.
 *
 * @code{.c}
 * pbl_net_phy_add_listener(phy, &mac->listener);
 * ret = pbl_net_phy_start(phy, PBL_NET_PHY_ADV_ALL);
 * ...
 * ret = pbl_net_phy_stop(phy);
 * @endcode
 * @{
 */

/** Advertise 10BASE-T half duplex. */
#define PBL_NET_PHY_ADV_10_HALF PBL_BIT(0)
/** Advertise 10BASE-T full duplex. */
#define PBL_NET_PHY_ADV_10_FULL PBL_BIT(1)
/** Advertise 100BASE-TX half duplex. */
#define PBL_NET_PHY_ADV_100_HALF PBL_BIT(2)
/** Advertise 100BASE-TX full duplex. */
#define PBL_NET_PHY_ADV_100_FULL PBL_BIT(3)
/** Advertise every mode the PHY has. */
#define PBL_NET_PHY_ADV_ALL                                                       \
  (PBL_NET_PHY_ADV_10_HALF | PBL_NET_PHY_ADV_10_FULL | PBL_NET_PHY_ADV_100_HALF | \
   PBL_NET_PHY_ADV_100_FULL)

/** @brief Link speeds. */
enum pbl_net_phy_speed {
  /** 10 Mb/s. */
  PBL_NET_PHY_SPEED_10,
  /** 100 Mb/s. */
  PBL_NET_PHY_SPEED_100,
};

/** @brief Link state. */
struct pbl_net_phy_link {
  /** The link is up; the other fields only mean something then. */
  bool up;
  /** Full duplex, else half. */
  bool full_duplex;
  /** Speed. */
  enum pbl_net_phy_speed speed;
};

struct pbl_net_phy;

/** @brief Ethernet PHY listener. */
struct pbl_net_phy_listener {
  /** The link came up or went down. */
  void (*link_changed)(const struct pbl_net_phy *phy, const struct pbl_net_phy_link *link,
                       struct pbl_net_phy_listener *listener);
  /** @cond INTERNAL_HIDDEN */
  struct pbl_net_phy_listener *next;
  /** @endcond */
};

/** @brief Ethernet PHY driver operations, called with the device lock held. */
struct pbl_net_phy_ops {
  /**
   * Optional. Set the PHY up, powered as after a reset, as the MAC may need its clocks to come up.
   * Returns 0 or a negative errno.
   */
  int (*init)(const struct pbl_net_phy *phy);
  /**
   * Power the PHY up, start negotiating the @p adv modes and watching the link. Returns 0 or a
   * negative errno.
   */
  int (*start)(const struct pbl_net_phy *phy, uint32_t adv);
  /** Stop watching the link and power the PHY down. Returns 0 or a negative errno. */
  int (*stop)(const struct pbl_net_phy *phy);
  /** Read the link state. Returns 0 or a negative errno. */
  int (*get_link)(const struct pbl_net_phy *phy, struct pbl_net_phy_link *link);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_net_phy_state {
  struct pbl_mutex lock;
  struct pbl_mutex report_lock;
  const struct pbl_net_phy *phy;
  struct pbl_net_phy_listener *listeners;
  struct pbl_delayed_work poll;
  struct pbl_net_phy_link link;
  bool started;
};
/** @endcond */

/** @brief Ethernet PHY. */
struct pbl_net_phy {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_net_phy_ops *ops;
  /** Runtime state. */
  struct pbl_net_phy_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_net_phy_class;

int pbl_net_phy_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of an Ethernet PHY.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_NET_PHY_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);       \
  static struct pbl_net_phy_state sym##_net_phy_state

/**
 * @brief Initialize a struct pbl_net_phy.
 *
 * @param sym Symbol of the instance, as passed to PBL_NET_PHY_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, the MDIO bus, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_NET_PHY_INIT(sym, _name, _parent, _ops)                                              \
  {                                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_net_phy_dev_init, _parent, &pbl_net_phy_class), \
    .ops = (_ops),                                                                               \
    .state = &sym##_net_phy_state,                                                               \
  }

/**
 * @brief Power a PHY up and start negotiating a link.
 *
 * @param phy Ethernet PHY.
 * @param adv Modes to advertise, PBL_NET_PHY_ADV_* flags; those the PHY lacks are left out.
 * @return 0, @c -EALREADY if started, @c -EINVAL if @p adv has no mode, or another negative
 * errno.
 */
int pbl_net_phy_start(const struct pbl_net_phy *phy, uint32_t adv);

/**
 * @brief Stop a PHY and power it down.
 *
 * A link that was up is reported down.
 *
 * @param phy Ethernet PHY.
 * @return 0, @c -EALREADY if stopped, or another negative errno.
 */
int pbl_net_phy_stop(const struct pbl_net_phy *phy);

/**
 * @brief Get the link state last reported to the listeners.
 *
 * @param phy Ethernet PHY.
 * @param[out] link Link state, down while the PHY is stopped.
 */
void pbl_net_phy_get_link(const struct pbl_net_phy *phy, struct pbl_net_phy_link *link);

/**
 * @brief Add a listener to a PHY.
 *
 * @param phy Ethernet PHY.
 * @param listener Listener, not added yet, which stays in use.
 */
void pbl_net_phy_add_listener(const struct pbl_net_phy *phy, struct pbl_net_phy_listener *listener);

/** @} */
