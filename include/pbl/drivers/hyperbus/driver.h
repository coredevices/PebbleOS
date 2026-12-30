/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/hyperbus.h>

/**
 * @defgroup drivers_hyperbus_driver HyperBus controller drivers
 * @ingroup drivers_hyperbus
 * @brief Interface for HyperBus controller drivers.
 *
 * A driver embeds a struct pbl_hyperbus in its instance, sets it up with PBL_HYPERBUS_INIT(), and
 * implements the struct pbl_hyperbus_ops the class calls.
 * @{
 */

/** @brief Driver operations. */
struct pbl_hyperbus_ops {
  /** Ungate the controller. Returns 0 or a negative errno. */
  int (*enable)(const struct pbl_hyperbus *bus);
  /** Gate the controller. Callable with interrupts disabled. */
  void (*disable)(const struct pbl_hyperbus *bus);
  /** Get the bus clock rate, in Hz. Returns 0 or a negative errno. */
  int (*get_rate)(const struct pbl_hyperbus *bus, uint32_t *rate_hz);
  /**
   * Set the bus up for the memory, calibrating it if the controller needs to, and map the
   * memory. Returns its CPU address in @p base, or a negative errno.
   */
  int (*configure)(const struct pbl_hyperbus *bus, const struct pbl_hyperbus_config *cfg,
                   uintptr_t *base);
  /** Read a register. Callable with interrupts disabled. Returns 0 or a negative errno. */
  int (*read_reg)(const struct pbl_hyperbus *bus, uint32_t addr, uint16_t *val);
  /** Write a register. Callable with interrupts disabled. Returns 0 or a negative errno. */
  int (*write_reg)(const struct pbl_hyperbus *bus, uint32_t addr, uint16_t val);
  /**
   * Pulse CS, which wakes a sleeping memory up. Callable with interrupts disabled. Returns 0 or
   * a negative errno.
   */
  int (*wake)(const struct pbl_hyperbus *bus);
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_hyperbus_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_hyperbus of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_HYPERBUS_INIT(sym, _name, _parent, _ops)                                 \
  {                                                                                  \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, nullptr, _parent, &pbl_hyperbus_class), \
    .ops = (_ops),                                                                   \
  }

/** @} */
