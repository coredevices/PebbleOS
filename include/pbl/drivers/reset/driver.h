/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/reset.h>

/**
 * @defgroup drivers_reset_driver Reset controller drivers
 * @ingroup drivers_reset
 * @brief Interface for reset controller drivers.
 *
 * A driver embeds a struct pbl_reset_controller in its instance, sets it up with
 * PBL_RESET_CONTROLLER_STATE_DEFINE() and PBL_RESET_CONTROLLER_INIT(), and implements the
 * struct pbl_reset_controller_ops the class calls.
 * @{
 */

/** @brief Reset controller driver operations, called with interrupts locked. */
struct pbl_reset_controller_ops {
  /** Put a line in reset. Returns 0 or a negative errno. */
  int (*assert)(const struct pbl_reset_controller *ctrl, uint32_t id);
  /** Take a line out of reset. Returns 0 or a negative errno. */
  int (*deassert)(const struct pbl_reset_controller *ctrl, uint32_t id);
};

/** @brief A reset controller. */
struct pbl_reset_controller {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_reset_controller_ops *ops;
  /** Number of reset lines. */
  uint16_t num_resets;
};

/**
 * @brief Define the class state of reset controller @p sym, for the driver's define macro.
 *
 * @param sym Symbol of the controller instance.
 */
#define PBL_RESET_CONTROLLER_STATE_DEFINE(sym) PBL_DEVICE_STATE_DEFINE(sym)

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_reset_controller_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_reset_controller of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_RESET_CONTROLLER_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _num_resets Number of reset lines.
 */
#define PBL_RESET_CONTROLLER_INIT(sym, _name, _init, _parent, _ops, _num_resets)           \
  {                                                                                        \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_reset_controller_class), \
    .ops = (_ops),                                                                         \
    .num_resets = (_num_resets),                                                           \
  }

/** @} */
