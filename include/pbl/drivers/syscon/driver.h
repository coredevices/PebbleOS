/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/syscon.h>

/**
 * @defgroup drivers_syscon_driver System controller drivers
 * @ingroup drivers_syscon
 * @brief Interface for system controller drivers.
 *
 * A driver embeds a struct pbl_syscon in its instance, sets it up with
 * PBL_SYSCON_STATE_DEFINE() and PBL_SYSCON_INIT(), and implements the
 * struct pbl_syscon_ops the class calls.
 * @{
 */

/** @brief System controller driver operations. */
struct pbl_syscon_ops {
  /** Read a register. */
  int (*read)(const struct pbl_syscon *syscon, uint32_t offset, uint32_t *val);
  /** Write a register. */
  int (*write)(const struct pbl_syscon *syscon, uint32_t offset, uint32_t val);
};

/** @brief System controller. */
struct pbl_syscon {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_syscon_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_syscon_class;
/** @endcond */

/**
 * @brief Define the class state of a system controller.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_SYSCON_STATE_DEFINE(sym) PBL_DEVICE_STATE_DEFINE(sym)

/**
 * @brief Initialize a struct pbl_syscon.
 *
 * @param sym Symbol of the instance, as passed to PBL_SYSCON_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_SYSCON_INIT(sym, _name, _parent, _ops)                                 \
  {                                                                                \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, nullptr, _parent, &pbl_syscon_class), \
    .ops = (_ops),                                                                 \
  }

/** @} */
