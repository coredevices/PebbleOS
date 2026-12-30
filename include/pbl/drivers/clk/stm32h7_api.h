/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>

/**
 * @defgroup drivers_clk_stm32h7_api STM32H7 RCC calls
 * @ingroup drivers_clk_stm32h7
 * @brief What users of the STM32H7 RCC call beyond the class.
 * @{
 */

/**
 * @brief Read the reset flags of the core running the code.
 *
 * The RCC keeps the causes of the resets since the flags were last cleared.
 *
 * @param ctrl The RCC.
 * @param clear Clear the flags after reading them.
 * @return The RSR register, which shows each core its own, @c RCC_RSR_ bits of
 * hardware/stm32h7_rcc.h.
 */
uint32_t pbl_clk_stm32h7_reset_flags(const struct pbl_clk_controller *ctrl, bool clear);

/** @} */
