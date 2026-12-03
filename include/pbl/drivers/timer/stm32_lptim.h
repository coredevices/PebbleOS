/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/reset.h>
#include <pbl/drivers/timer/driver.h>
#include <pbl/kernel/reboot.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_timer_stm32_lptim STM32 LPTIM timer
 * @ingroup drivers_timer
 * @brief Clock source and clock event device on an STM32 LPTIM, counting its kernel clock. It
 * keeps running and wakes the CPU up in Stop mode, through its EXTI line.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_stm32_lptim_state {
  uint64_t rate_mhz;
  bool started;
  /** Whether a compare value was written, and the count it was written at. */
  bool cmp_written;
  uint32_t cmp_at;
  /** The event programmed: from a count, a number of counts on, or raised by software. */
  uint32_t start;
  uint32_t delta;
  bool forced;
  /** The compare match fires at every wrap: only an armed one may be an event. */
  atomic_bool armed;
};

struct pbl_timer_stm32_lptim {
  struct pbl_timer_stm32_lptim_state *state;
  const struct pbl_clocksource *cs;
  const struct pbl_clockevent *ce;
  uintptr_t base;
  /** EXTI line, which passes the interrupt through and wakes the CPU from Stop. */
  struct pbl_irq_spec irq;
  struct pbl_clk clk;
  struct pbl_reset rst;
};

struct pbl_timer_stm32_lptim_cs {
  struct pbl_clocksource cs;
  const struct pbl_timer_stm32_lptim *lptim;
};

struct pbl_timer_stm32_lptim_ce {
  struct pbl_clockevent ce;
  const struct pbl_timer_stm32_lptim *lptim;
};

extern const struct pbl_clocksource_ops pbl_timer_stm32_lptim_cs_ops;
extern const struct pbl_clockevent_ops pbl_timer_stm32_lptim_ce_ops;
int pbl_timer_stm32_lptim_cs_init(const struct pbl_device *dev);
int pbl_timer_stm32_lptim_ce_init(const struct pbl_device *dev);
void pbl_timer_stm32_lptim_sys_off(enum pbl_sys_off_mode mode, void *user_data);

// A compare value takes a few counts to reach the counter domain; one closer than this may be
// passed before it does, and is raised by software
#define PBL_TIMER_STM32_LPTIM__CMP_LATENCY  3U
#define PBL_TIMER_STM32_LPTIM__MIN_DELTA    (PBL_TIMER_STM32_LPTIM__CMP_LATENCY + 2U)
#define PBL_TIMER_STM32_LPTIM__COUNTER_BITS 16U
#define PBL_TIMER_STM32_LPTIM__MAX_DELTA    (PBL_BIT(PBL_TIMER_STM32_LPTIM__COUNTER_BITS - 1U) - 1U)
/** @endcond */

/**
 * @brief Define the clock source and clock event device of an LPTIM.
 *
 * They are @c sym_cs and @c sym_ce.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Base address.
 * @param _irq EXTI line, a struct pbl_irq_spec.
 * @param _clk Kernel clock, a struct pbl_clk.
 * @param _rst Reset, a struct pbl_reset.
 */
#define PBL_TIMER_STM32_LPTIM_DEFINE(sym, _name, _base, _irq, _clk, _rst)                         \
  extern const struct pbl_timer_stm32_lptim_cs sym##_cs_inst;                                     \
  extern const struct pbl_timer_stm32_lptim_ce sym##_ce_inst;                                     \
  static struct pbl_timer_stm32_lptim_state sym##_state;                                          \
  static const struct pbl_timer_stm32_lptim sym##_lptim = {                                       \
    .state = &sym##_state,                                                                        \
    .cs = &sym##_cs_inst.cs,                                                                      \
    .ce = &sym##_ce_inst.ce,                                                                      \
    .base = (_base),                                                                              \
    .irq = _irq,                                                                                  \
    .clk = _clk,                                                                                  \
    .rst = _rst,                                                                                  \
  };                                                                                              \
  PBL_DEVICE_STATE_DEFINE(sym##_cs);                                                              \
  PBL_DEVICE_INSTANCE(sym##_cs, struct pbl_timer_stm32_lptim_cs, struct pbl_clocksource, cs){     \
    .cs =                                                                                         \
        PBL_CLOCKSOURCE_INIT(sym##_cs, _name, pbl_timer_stm32_lptim_cs_init, nullptr,             \
                             &pbl_timer_stm32_lptim_cs_ops, PBL_TIMER_STM32_LPTIM__COUNTER_BITS), \
    .lptim = &sym##_lptim,                                                                        \
  };                                                                                              \
  PBL_DEVICE_STATE_DEFINE(sym##_ce);                                                              \
  PBL_DEVICE_INSTANCE(sym##_ce, struct pbl_timer_stm32_lptim_ce, struct pbl_clockevent, ce){      \
    .ce = PBL_CLOCKEVENT_INIT(sym##_ce, _name, pbl_timer_stm32_lptim_ce_init, nullptr,            \
                              &pbl_timer_stm32_lptim_ce_ops, PBL_TIMER_STM32_LPTIM__MIN_DELTA,    \
                              PBL_TIMER_STM32_LPTIM__MAX_DELTA),                                  \
    .lptim = &sym##_lptim,                                                                        \
  };                                                                                              \
  PBL_SYS_OFF_HANDLER_DEFINE(sym##_off, PBL_SYS_OFF_POWER_OFF, PBL_SYS_OFF_PRIO_LOW,              \
                             pbl_timer_stm32_lptim_sys_off, (void *)&sym##_lptim)

/** @} */
