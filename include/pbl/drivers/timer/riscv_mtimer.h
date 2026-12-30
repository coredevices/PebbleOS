/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/timer/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_timer_riscv_mtimer RISC-V machine timer
 * @ingroup drivers_timer
 * @brief Clock event device on the machine timer of a RISC-V hart, in a CLINT.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_riscv_mtimer {
  struct pbl_clockevent ce;
  uintptr_t base;
  uint32_t rate_hz;
};

extern const struct pbl_clockevent_ops pbl_timer_riscv_mtimer_ops;
int pbl_timer_riscv_mtimer_init(const struct pbl_device *dev);
void pbl_timer_riscv_mtimer_isr(const struct pbl_timer_riscv_mtimer *mtimer);

#define PBL_TIMER_RISCV_MTIMER__MIN_DELTA 16U
#define PBL_TIMER_RISCV_MTIMER__MAX_DELTA UINT32_MAX
/** @endcond */

/**
 * @brief Define the clock event device of the machine timer, and connect its interrupt.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Base address of the CLINT.
 * @param _rate_hz Rate of the timer, the timebase of the hart.
 */
#define PBL_TIMER_RISCV_MTIMER_DEFINE(sym, _name, _base, _rate_hz)                            \
  PBL_DEVICE_STATE_DEFINE(sym);                                                               \
  PBL_DEVICE_INSTANCE(sym, struct pbl_timer_riscv_mtimer, struct pbl_clockevent, ce) = {      \
    .ce = PBL_CLOCKEVENT_INIT(sym, _name, pbl_timer_riscv_mtimer_init, nullptr,               \
                              &pbl_timer_riscv_mtimer_ops, PBL_TIMER_RISCV_MTIMER__MIN_DELTA, \
                              PBL_TIMER_RISCV_MTIMER__MAX_DELTA),                             \
    .base = (_base),                                                                          \
    .rate_hz = (_rate_hz),                                                                    \
  };                                                                                          \
  /* The core fixes the priority of its timer */                                              \
  PBL_IRQ_CONNECT_NUM(ARCH_IRQ_MTIMER, 0, pbl_timer_riscv_mtimer_isr, &sym##_inst, 0)

/** @} */
