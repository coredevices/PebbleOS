/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/timer/driver.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_timer_arm_systick Arm SysTick timer
 * @ingroup drivers_timer
 * @brief Clock event device on the Arm SysTick timer, counting CPU cycles. It stops in deep sleep.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_arm_systick {
  struct pbl_clockevent ce;
  uintptr_t base;
  uint32_t rate_hz;
};

extern const struct pbl_clockevent_ops pbl_timer_arm_systick_ops;
int pbl_timer_arm_systick_init(const struct pbl_device *dev);
void pbl_timer_arm_systick_isr(const struct pbl_timer_arm_systick *systick);

#define PBL_TIMER_ARM_SYSTICK__MIN_DELTA 64U
#define PBL_TIMER_ARM_SYSTICK__MAX_DELTA PBL_BIT(24)
/** @endcond */

/**
 * @brief Define the clock event device of the SysTick timer, and its exception handler.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Base address.
 * @param _rate_hz Counter rate, the CPU clock.
 */
#define PBL_TIMER_ARM_SYSTICK_DEFINE(sym, _name, _base, _rate_hz)                           \
  PBL_DEVICE_STATE_DEFINE(sym);                                                             \
  PBL_DEVICE_INSTANCE(sym, struct pbl_timer_arm_systick, struct pbl_clockevent, ce){        \
    .ce = PBL_CLOCKEVENT_INIT(sym, _name, pbl_timer_arm_systick_init, nullptr,              \
                              &pbl_timer_arm_systick_ops, PBL_TIMER_ARM_SYSTICK__MIN_DELTA, \
                              PBL_TIMER_ARM_SYSTICK__MAX_DELTA),                            \
    .base = (_base),                                                                        \
    .rate_hz = (_rate_hz),                                                                  \
  };                                                                                        \
  void SysTick_Handler(void);                                                               \
  void SysTick_Handler(void) {                                                              \
    pbl_timer_arm_systick_isr(&sym##_inst);                                                 \
  }

/** @} */
