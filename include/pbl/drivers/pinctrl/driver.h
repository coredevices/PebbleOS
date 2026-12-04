/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/pinctrl.h>

/**
 * @defgroup drivers_pinctrl_driver Pin controller drivers
 * @ingroup drivers_pinctrl
 * @brief Interface for pin controller drivers.
 *
 * A driver embeds a struct pbl_pinctrl_controller in its instance, sets it up with
 * PBL_PINCTRL_CONTROLLER_INIT(), and implements the struct pbl_pinctrl_controller_ops the class
 * calls.
 * @{
 */

/** @brief Class of the pin controllers. */
extern const struct pbl_device_class pbl_pinctrl_class;

/** @brief Pin controller driver operations. */
struct pbl_pinctrl_controller_ops {
  /** Optional. Initialize the controller, before its own state is selected. Returns 0 or a
   * negative errno. */
  int (*init)(const struct pbl_pinctrl_controller *ctrl);
  /** Configure pins. @p reg is the consumer's register base. Returns 0 or a negative errno. */
  int (*configure)(const struct pbl_pinctrl_controller *ctrl, const uint32_t *pins,
                   uint8_t num_pins, uintptr_t reg);
  /** Optional. Read the raw configuration register of a pad, for the shell, which drivers only
   * give it with CONFIG_PINCTRL_SHELL. Returns 0 or a negative errno. */
  int (*get)(const struct pbl_pinctrl_controller *ctrl, uint16_t pad, uint32_t *val);
};

/** @brief A pin controller. */
struct pbl_pinctrl_controller {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_pinctrl_controller_ops *ops;
  /** Number of pads. */
  uint16_t num_pads;
  /** State of the controller's own, selected at init, or NULL. */
  const struct pbl_pinctrl_state *hog;
};

/** @cond INTERNAL_HIDDEN */
int pbl_pinctrl_controller_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Initializer for the struct pbl_pinctrl_controller of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _num_pads Number of pads.
 * @param _hog State of the controller's own, selected at init, or NULL.
 */
#define PBL_PINCTRL_CONTROLLER_INIT(sym, _name, _parent, _ops, _num_pads, _hog)        \
  {                                                                                    \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_pinctrl_controller_dev_init, _parent, \
                                 &pbl_pinctrl_class),                                  \
    .ops = (_ops),                                                                     \
    .num_pads = (_num_pads),                                                           \
    .hog = (_hog),                                                                     \
  }

/** @} */
