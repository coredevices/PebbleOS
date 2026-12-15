/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/rng/driver.h>

/**
 * @defgroup drivers_rng_stm32 ST STM32 RNG
 * @ingroup drivers_rng
 * @brief True random number generator of the STM32.
 * @{
 */

/** @brief RNG. */
struct pbl_rng_stm32 {
  /** Random number generator. */
  struct pbl_rng rng;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rng_ops pbl_rng_stm32_ops;
/** @endcond */

/**
 * @brief Define the RNG.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 */
#define PBL_RNG_STM32_DEFINE(sym, _name, _base, _clk)                     \
  PBL_RNG_STATE_DEFINE(sym);                                              \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rng_stm32, struct pbl_rng, rng) = { \
    .rng = PBL_RNG_INIT(sym, _name, nullptr, &pbl_rng_stm32_ops),         \
    .base = (_base),                                                      \
    .clk = _clk,                                                          \
  }

/** @} */
