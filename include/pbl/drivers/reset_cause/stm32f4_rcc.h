/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset_cause/driver.h>

/**
 * @defgroup drivers_reset_cause_stm32f4_rcc ST STM32F4 RCC
 * @ingroup drivers_reset_cause
 * @brief Reset flags latched by the RCC of the STM32F4.
 * @{
 */

/** @brief ST STM32F4 RCC reset cause. */
struct pbl_reset_cause_stm32f4_rcc {
  /** Reset cause. */
  struct pbl_reset_cause rc;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_cause_ops pbl_reset_cause_stm32f4_rcc_ops;
/** @endcond */

/**
 * @brief Define a ST STM32F4 RCC reset cause.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers of the block.
 */
#define PBL_RESET_CAUSE_STM32F4_RCC_DEFINE(sym, _name, _base)                                  \
  PBL_RESET_CAUSE_STATE_DEFINE(sym);                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reset_cause_stm32f4_rcc, struct pbl_reset_cause, rc) = { \
    .rc = PBL_RESET_CAUSE_INIT(sym, _name, nullptr, &pbl_reset_cause_stm32f4_rcc_ops),         \
    .base = (_base),                                                                           \
  }

/** @} */
