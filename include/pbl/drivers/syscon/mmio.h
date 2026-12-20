/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/syscon/driver.h>

/**
 * @defgroup drivers_syscon_mmio Memory-mapped
 * @ingroup drivers_syscon
 * @brief System controller whose registers are memory-mapped.
 * @{
 */

/** @brief Memory-mapped system controller. */
struct pbl_syscon_mmio {
  /** System controller. */
  struct pbl_syscon syscon;
  /** Registers. */
  uintptr_t base;
  /** Width of the register accesses, in bytes: 1, 2 or 4. */
  uint8_t io_width;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_syscon_ops pbl_syscon_mmio_ops;
/** @endcond */

/**
 * @brief Define a memory-mapped system controller.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _io_width Width of the register accesses, in bytes: 1, 2 or 4.
 */
#define PBL_SYSCON_MMIO_DEFINE(sym, _name, _base, _io_width)                      \
  PBL_SYSCON_STATE_DEFINE(sym);                                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_syscon_mmio, struct pbl_syscon, syscon) = { \
    .syscon = PBL_SYSCON_INIT(sym, _name, nullptr, &pbl_syscon_mmio_ops),         \
    .base = (_base),                                                              \
    .io_width = (_io_width),                                                      \
  }

/** @} */
