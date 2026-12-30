/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk/driver.h>

/**
 * @defgroup drivers_clk_stm32f4 STM32F4 RCC
 * @ingroup drivers_clk
 * @brief Clocks of the STM32F4 RCC.
 *
 * The gates, numbered by their bit from AHB1ENR, then the clocks of
 * dt-bindings/clock/stm32fx-clock.h. The PLLs run from the HSI, the RTC from the LSE.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define STM32F4_CLK_NUM_GATES 0xa0U
/** @endcond */

/**
 * @brief Clock number from the two cells of the binding.
 *
 * @param _type 0 for a gate, 1 for another clock.
 * @param _index Bit of the gate from AHB1ENR, or the clock of dt-bindings/clock/stm32fx-clock.h.
 */
#define STM32F4_CLK_ID(_type, _index)                        \
  ((_type) != 0 ? STM32F4_CLK_NUM_GATES + (uint32_t)(_index) \
                : ((_index) < 0x80 ? (uint32_t)(_index) : (uint32_t)(_index) - 0x20U))

/** @cond INTERNAL_HIDDEN */
#define PBL_CLK_STM32F4_NUM_CLKS (STM32F4_CLK_NUM_GATES + 27U)
/** @endcond */

/** @brief STM32F4 RCC. */
struct pbl_clk_stm32f4 {
  /** Clock controller. */
  struct pbl_clk_controller ctrl;
  /** Registers. */
  uintptr_t base;
  /** PWR registers. */
  uintptr_t pwr;
  /** The LSE pins take an external clock, not a crystal. */
  bool lse_bypass;
  /** Assigned clocks, ending with an empty entry. */
  const struct pbl_clk_assigned *assigned;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clk_controller_ops pbl_clk_stm32f4_ops;
int pbl_clk_stm32f4_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the RCC.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers.
 * @param _pwr PWR registers.
 * @param _lse_bypass Whether the LSE pins take an external clock.
 * @param ... Assigned clocks, PBL_CLK_ASSIGNED() initializers.
 */
#define PBL_CLK_STM32F4_DEFINE(sym, _name, _base, _pwr, _lse_bypass, ...)                         \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, PBL_CLK_STM32F4_NUM_CLKS);                                 \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_stm32f4, struct pbl_clk_controller, ctrl) = {           \
    .ctrl =                                                                                       \
        PBL_CLK_CONTROLLER_INIT(sym, _name, pbl_clk_stm32f4_init, nullptr, &pbl_clk_stm32f4_ops), \
    .base = (_base),                                                                              \
    .pwr = (_pwr),                                                                                \
    .lse_bypass = (_lse_bypass),                                                                  \
    .assigned = sym##_assigned,                                                                   \
  }

/** @} */
