/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/xccela.h>

/**
 * @defgroup drivers_xccela_driver Xccela bus controller drivers
 * @ingroup drivers_xccela
 * @brief Interface for Xccela bus controller drivers.
 *
 * A driver embeds a struct pbl_xccela in its instance, sets it up with PBL_XCCELA_INIT(), and
 * implements the struct pbl_xccela_ops the class calls.
 * @{
 */

/** @brief Driver operations. */
struct pbl_xccela_ops {
  /** Ungate the controller. Returns 0 or a negative errno. */
  int (*enable)(const struct pbl_xccela *bus);
  /** Gate the controller. Callable with interrupts disabled. */
  void (*disable)(const struct pbl_xccela *bus);
  /** Get the bus clock rate, in Hz. Returns 0 or a negative errno. */
  int (*get_rate)(const struct pbl_xccela *bus, uint32_t *rate_hz);
  /**
   * Set the bus up for the memory, 8 bits wide, and map the memory. Returns its CPU address in
   * @p base, or a negative errno.
   */
  int (*configure)(const struct pbl_xccela *bus, const struct pbl_xccela_config *cfg,
                   uintptr_t *base);
  /** Set the data lines of the mapped accesses. Returns 0 or @c -EINVAL. */
  int (*set_width)(const struct pbl_xccela *bus, uint8_t width);
  /** Read a mode register. Callable with interrupts disabled. Returns 0 or a negative errno. */
  int (*read_reg)(const struct pbl_xccela *bus, uint8_t reg, uint8_t *val);
  /** Write a mode register. Callable with interrupts disabled. Returns 0 or a negative errno. */
  int (*write_reg)(const struct pbl_xccela *bus, uint8_t reg, uint8_t val);
  /** Send the global reset command. Returns 0 or a negative errno. */
  int (*reset)(const struct pbl_xccela *bus);
  /**
   * Pulse CS, which wakes a sleeping memory up. Callable with interrupts disabled. Returns 0 or
   * a negative errno.
   */
  int (*wake)(const struct pbl_xccela *bus);
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_xccela_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_xccela of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_DEVICE_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_XCCELA_INIT(sym, _name, _parent, _ops)                                 \
  {                                                                                \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, nullptr, _parent, &pbl_xccela_class), \
    .ops = (_ops),                                                                 \
  }

/** @} */
