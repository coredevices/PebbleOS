/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/timer/driver.h>

/**
 * @defgroup drivers_timer_pac55xx_gptimer PAC55XX GP timer
 * @ingroup drivers_timer
 * @brief Clock source on a general-purpose timer of the Qorvo PAC55XX.
 *
 * The 24-bit timer counts down from its top, reloading it, at its clock divided down to at most
 * 16 MHz, so that it wraps every second or more.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_pac55xx_gptimer {
  struct pbl_clocksource cs;
  uintptr_t base;
  struct pbl_clk clk;
};

extern const struct pbl_clocksource_ops pbl_timer_pac55xx_gptimer_ops;
int pbl_timer_pac55xx_gptimer_init(const struct pbl_device *dev);

#define PBL_TIMER_PAC55XX_GPTIMER__BITS 24U
/** @endcond */

/**
 * @brief Define a clock source on a PAC55XX GP timer.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Timer clock, from PBL_CLK().
 */
#define PBL_TIMER_PAC55XX_GPTIMER_DEFINE(sym, _name, _base, _clk)                                \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                  \
  PBL_DEVICE_INSTANCE(sym, struct pbl_timer_pac55xx_gptimer, struct pbl_clocksource, cs) = {     \
    .cs = PBL_CLOCKSOURCE_INIT(sym, _name, pbl_timer_pac55xx_gptimer_init, nullptr,              \
                               &pbl_timer_pac55xx_gptimer_ops, PBL_TIMER_PAC55XX_GPTIMER__BITS), \
    .base = (_base),                                                                             \
    .clk = _clk,                                                                                 \
  }

/** @} */
