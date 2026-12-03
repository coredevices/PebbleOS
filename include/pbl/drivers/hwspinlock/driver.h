/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/hwspinlock.h>

/**
 * @defgroup drivers_hwspinlock_driver Hardware spinlock controller drivers
 * @ingroup drivers_hwspinlock
 * @brief Interface for hardware spinlock controller drivers.
 *
 * A driver embeds a struct pbl_hwspinlock_controller in its instance, sets it up with
 * PBL_HWSPINLOCK_CONTROLLER_STATE_DEFINE() and PBL_HWSPINLOCK_CONTROLLER_INIT(), and implements
 * the struct pbl_hwspinlock_controller_ops the class calls.
 * @{
 */

/** @brief Hardware spinlock controller driver operations, called with interrupts locked. */
struct pbl_hwspinlock_controller_ops {
  /** Try to take a lock: 0 when taken, -EBUSY when another processor holds it. */
  int (*trylock)(const struct pbl_hwspinlock_controller *ctrl, uint32_t id);
  /** Release a lock taken with trylock. */
  void (*unlock)(const struct pbl_hwspinlock_controller *ctrl, uint32_t id);
};

/** @brief A hardware spinlock controller. */
struct pbl_hwspinlock_controller {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_hwspinlock_controller_ops *ops;
  /** Number of locks. */
  uint16_t num_locks;
};

/**
 * @brief Define the class state of hardware spinlock controller @p sym, for the driver's define
 * macro.
 *
 * @param sym Symbol of the controller instance.
 */
#define PBL_HWSPINLOCK_CONTROLLER_STATE_DEFINE(sym) PBL_DEVICE_STATE_DEFINE(sym)

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_hwspinlock_controller_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_hwspinlock_controller of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_HWSPINLOCK_CONTROLLER_STATE_DEFINE().
 * @param _name Name.
 * @param _init Device init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _num_locks Number of locks.
 */
#define PBL_HWSPINLOCK_CONTROLLER_INIT(sym, _name, _init, _parent, _ops, _num_locks)            \
  {                                                                                             \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_hwspinlock_controller_class), \
    .ops = (_ops),                                                                              \
    .num_locks = (_num_locks),                                                                  \
  }

/** @} */
