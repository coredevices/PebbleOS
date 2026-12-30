/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset/driver.h>

/**
 * @defgroup reset_stm32 STM32 RCC
 * @ingroup drivers_reset
 * @brief Reset controller of the STM32G4, STM32H7 and STM32L5 RCC.
 *
 * Its lines are numbered as the bindings do, as dt-bindings/mfd/stm32h7-rcc.h: the bit of a
 * peripheral in the reset registers, eight per byte of offset in the RCC.
 * @{
 */

extern const struct pbl_reset_controller pbl_reset_stm32_rcc;

/** The RCC, as a reset controller. */
#define STM32_RCC_RESET (&pbl_reset_stm32_rcc)

/** @brief RCC reset controller. */
struct pbl_reset_stm32 {
  /** Reset controller. */
  struct pbl_reset_controller ctrl;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_controller_ops pbl_reset_stm32_ops;
/** @endcond */

/**
 * @brief Define the reset controller of the RCC.
 *
 * @param sym Symbol of the controller.
 * @param _name Name of the RCC; the controller is named after it.
 * @param _base RCC registers.
 * @param _size Size of the RCC registers, whose every bit is a line.
 */
#define PBL_RESET_STM32_DEFINE(sym, _name, _base, _size)                                           \
  PBL_RESET_CONTROLLER_STATE_DEFINE(sym);                                                          \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reset_stm32, struct pbl_reset_controller, ctrl) = {          \
    .ctrl = PBL_RESET_CONTROLLER_INIT(sym, _name "_reset", nullptr, nullptr, &pbl_reset_stm32_ops, \
                                      (_size) * 8U),                                               \
    .base = (_base),                                                                               \
  }

/** @} */
