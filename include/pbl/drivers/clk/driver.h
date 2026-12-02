/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/clk.h>

/**
 * @defgroup drivers_clk_driver Clock controller drivers
 * @ingroup drivers_clk
 * @brief Interface for clock controller drivers.
 *
 * A driver embeds a struct pbl_clk_controller in its instance, sets it up with
 * PBL_CLK_CONTROLLER_STATE_DEFINE() and PBL_CLK_CONTROLLER_INIT(), and implements the
 * struct pbl_clk_controller_ops the class calls.
 * @{
 */

/** @brief Clock controller driver operations, called with interrupts locked. */
struct pbl_clk_controller_ops {
  /** Ungate a clock, or NULL if the clocks always run. Returns 0 or a negative errno. */
  int (*enable)(const struct pbl_clk_controller *ctrl, uint32_t id);
  /** Gate a clock, or NULL if the clocks always run. Returns 0 or a negative errno. */
  int (*disable)(const struct pbl_clk_controller *ctrl, uint32_t id);
  /**
   * Get a clock's rate in mHz from its parent's, 0 for a clock without one, or NULL if each
   * clock runs at its parent's rate. Returns 0 or a negative errno.
   */
  int (*get_rate)(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                  uint64_t *rate_mhz);
  /**
   * Get a clock's parent, or NULL if the clocks have none. Returns 0, @c -ENOENT if the clock
   * has none, or another negative errno.
   */
  int (*get_parent)(const struct pbl_clk_controller *ctrl, uint32_t id, struct pbl_clk *parent);
  /**
   * Switch a clock to another parent, or NULL if no clock can. Returns 0, @c -EINVAL if it
   * cannot take that parent, or another negative errno.
   */
  int (*set_parent)(const struct pbl_clk_controller *ctrl, uint32_t id,
                    const struct pbl_clk *parent);
  /**
   * Set a clock's rate in mHz from its parent's, 0 for a clock without one, or NULL if no clock
   * can. Returns 0, @c -EINVAL if the clock cannot run at that rate exactly, or another negative
   * errno.
   */
  int (*set_rate)(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                  uint64_t parent_mhz);
};

/** @brief A clock controller. */
struct pbl_clk_controller {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_clk_controller_ops *ops;
  /** Enable count of each clock. */
  uint8_t *use_counts;
  /** Number of clocks. */
  uint16_t num_clks;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_clk_controller_class;
/** @endcond */

/**
 * @brief Define the class state of clock controller @p sym, for the driver's define macro.
 *
 * @param sym Symbol of the controller instance.
 * @param _num_clks Number of clocks.
 */
#define PBL_CLK_CONTROLLER_STATE_DEFINE(sym, _num_clks) \
  PBL_DEVICE_STATE_DEFINE(sym);                         \
  static uint8_t sym##_clk_use_counts[_num_clks]

/**
 * @brief Initializer for the struct pbl_clk_controller of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_CLK_CONTROLLER_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_CLK_CONTROLLER_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_clk_controller_class), \
    .ops = (_ops),                                                                       \
    .use_counts = sym##_clk_use_counts,                                                  \
    .num_clks = sizeof(sym##_clk_use_counts),                                            \
  }

/**
 * @brief Report a new rate to the notifiers of a clock and of the clocks below it.
 *
 * @param clk Clock whose rate changed.
 */
void pbl_clk_rate_changed(const struct pbl_clk *clk);

/** @} */
