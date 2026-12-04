/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset/driver.h>

/**
 * @defgroup reset_rp2350 RP2350 RESETS
 * @ingroup drivers_reset
 * @brief Reset controller of the RP2350.
 *
 * Its lines are numbered as the binding does, dt-bindings/reset/raspberrypi,rp2350-resets.h,
 * matching the bit positions of the RESETS registers.
 * @{
 */

extern const struct pbl_reset_controller pbl_reset_rp2350;

/** The RESETS block, as a reset controller. */
#define RP2350_RESETS (&pbl_reset_rp2350)

/** @brief RP2350 reset controller. */
struct pbl_reset_rp2350 {
  /** Reset controller. */
  struct pbl_reset_controller ctrl;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_controller_ops pbl_reset_rp2350_ops;
/** @endcond */

/** Number of reset lines of the RESETS block. */
#define PBL_RESET_RP2350_NUM_LINES 29U

/**
 * @brief Define the RP2350 reset controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base RESETS registers.
 */
#define PBL_RESET_RP2350_DEFINE(sym, _name, _base)                                         \
  PBL_RESET_CONTROLLER_STATE_DEFINE(sym);                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reset_rp2350, struct pbl_reset_controller, ctrl) {   \
    .ctrl = PBL_RESET_CONTROLLER_INIT(sym, _name, nullptr, nullptr, &pbl_reset_rp2350_ops, \
                                      PBL_RESET_RP2350_NUM_LINES),                         \
    .base = (_base),                                                                       \
  }

/** @} */
