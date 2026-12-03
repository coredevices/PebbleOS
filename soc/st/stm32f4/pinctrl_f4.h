/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/pinctrl/stm32.h>
#include <pbl/util/bits.h>

/**
 * @defgroup soc_stm32f4_pinctrl STM32F4 pin controller
 * @ingroup soc_st
 * @brief The STM32 pin controller, with GPIO pins driven at a level.
 *
 * A GPIO-mode pin with one of these options becomes an output at that level, set before its
 * mode. Every other pin is the STM32 driver's.
 * @{
 */

/** Output, driven low. */
#define PBL_PINCTRL_STM32F4_OUTPUT_LOW PBL_BIT(23)
/** Output, driven high. */
#define PBL_PINCTRL_STM32F4_OUTPUT_HIGH PBL_BIT(24)

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_pinctrl_controller_ops pbl_pinctrl_stm32f4_ops;
/** @endcond */

/**
 * @brief Define the pin controller, as PBL_PINCTRL_STM32_DEFINE().
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base Registers of port A.
 * @param _hwlock Lock of the port registers, from PBL_HWSPINLOCK(), or PBL_HWSPINLOCK_NONE.
 * @param ... Clocks of ports A to K, from PBL_CLK().
 */
#define PBL_PINCTRL_STM32F4_DEFINE(sym, _name, _base, _hwlock, ...)                         \
  PBL_DEVICE_STATE_DEFINE(sym);                                                             \
  PBL_DEVICE_INSTANCE(sym, struct pbl_pinctrl_stm32, struct pbl_pinctrl_controller, ctrl) { \
    .ctrl = PBL_PINCTRL_CONTROLLER_INIT(sym, _name, nullptr, &pbl_pinctrl_stm32f4_ops,      \
                                        PBL_PINCTRL_STM32_NUM_PORTS * 16U, nullptr),        \
    .base = (_base), .hwlock = _hwlock, .clks = {__VA_ARGS__},                              \
  }

/** @} */
