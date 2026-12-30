/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset_cause/driver.h>

/**
 * @defgroup drivers_reset_cause_stm32h7_rcc ST STM32H7 RCC
 * @ingroup drivers_reset_cause
 * @brief Reset flags latched by the RCC of the STM32H7.
 * @{
 */

/** @brief ST STM32H7 RCC reset cause. */
struct pbl_reset_cause_stm32h7_rcc {
  /** Reset cause. */
  struct pbl_reset_cause rc;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_cause_ops pbl_reset_cause_stm32h7_rcc_ops;
/** @endcond */

/**
 * @brief Define a ST STM32H7 RCC reset cause.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers of the block.
 */
#define PBL_RESET_CAUSE_STM32H7_RCC_DEFINE(sym, _name, _base)                                  \
  PBL_RESET_CAUSE_STATE_DEFINE(sym);                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reset_cause_stm32h7_rcc, struct pbl_reset_cause, rc) = { \
    .rc = PBL_RESET_CAUSE_INIT(sym, _name, nullptr, &pbl_reset_cause_stm32h7_rcc_ops),         \
    .base = (_base),                                                                           \
  }

/** @} */
