/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset_cause/driver.h>

/**
 * @defgroup drivers_reset_cause_qemu QEMU
 * @ingroup drivers_reset_cause
 * @brief Reset reason latched by the system controller of the QEMU Pebble machines.
 * @{
 */

/** @brief QEMU reset cause. */
struct pbl_reset_cause_qemu {
  /** Reset cause. */
  struct pbl_reset_cause rc;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_cause_ops pbl_reset_cause_qemu_ops;
/** @endcond */

/**
 * @brief Define a QEMU reset cause.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers of the block.
 */
#define PBL_RESET_CAUSE_QEMU_DEFINE(sym, _name, _base)                                  \
  PBL_RESET_CAUSE_STATE_DEFINE(sym);                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reset_cause_qemu, struct pbl_reset_cause, rc) = { \
    .rc = PBL_RESET_CAUSE_INIT(sym, _name, nullptr, &pbl_reset_cause_qemu_ops),         \
    .base = (_base),                                                                    \
  }

/** @} */
