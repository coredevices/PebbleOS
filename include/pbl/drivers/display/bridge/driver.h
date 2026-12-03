/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/device.h>
#include <pbl/drivers/display/bridge.h>

/**
 * @defgroup drivers_display_bridge_driver Display bridge drivers
 * @ingroup drivers_display_bridge
 * @brief Interface for display bridge drivers.
 *
 * A driver embeds a struct pbl_display_bridge in its instance, sets it up with
 * PBL_DISPLAY_BRIDGE_INIT(), and implements the struct pbl_display_bridge_ops the class calls.
 * @{
 */

/** @brief Bridge operations, callable from an interrupt. */
struct pbl_display_bridge_ops {
  /** Send a frame from the display controller. Returns 0 or a negative errno. */
  int (*refresh)(const struct pbl_display_bridge *bridge);
  /** Stop taking from the display controller while it is set up, or go on. */
  void (*hold)(const struct pbl_display_bridge *bridge, bool hold);
  /** Report the next tearing effect of the panel. Returns 0 or a negative errno. */
  int (*request_tear)(const struct pbl_display_bridge *bridge);
  /** Set the callback of the events. */
  void (*set_event_cb)(const struct pbl_display_bridge *bridge, pbl_display_bridge_event_cb_t cb,
                       void *arg);
};

/** @brief A bridge. */
struct pbl_display_bridge {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_display_bridge_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_display_bridge_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_display_bridge of bridge @p sym, with its device state
 * defined by PBL_DEVICE_STATE_DEFINE().
 *
 * @param sym Symbol of the bridge instance.
 * @param _name Name.
 * @param _parent Parent device, as the host the bridge is part of, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_DISPLAY_BRIDGE_INIT(sym, _name, _parent, _ops)                                 \
  {                                                                                        \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, nullptr, _parent, &pbl_display_bridge_class), \
    .ops = (_ops),                                                                         \
  }

/** @} */
