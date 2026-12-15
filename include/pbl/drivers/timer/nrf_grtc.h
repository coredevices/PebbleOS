/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/timer/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_timer_nrf_grtc nRF54L GRTC timer
 * @ingroup drivers_timer
 * @brief Clock source and clock event device on the GRTC, counting microseconds, kept from the
 * low-frequency clock in every sleep mode.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_nrf_grtc_state {
  bool started;
};

struct pbl_timer_nrf_grtc {
  struct pbl_timer_nrf_grtc_state *state;
  const struct pbl_clocksource *cs;
  const struct pbl_clockevent *ce;
  uintptr_t base;
  pbl_irq_t irq;
  /** SYSCOUNTER and interrupt group of the core, one per interrupt line. */
  uint8_t domain;
  /** Low-frequency clock, absent on a core that leaves it to another. */
  struct pbl_clk clk;
};

struct pbl_timer_nrf_grtc_cs {
  struct pbl_clocksource cs;
  const struct pbl_timer_nrf_grtc *grtc;
};

struct pbl_timer_nrf_grtc_ce {
  struct pbl_clockevent ce;
  const struct pbl_timer_nrf_grtc *grtc;
};

extern const struct pbl_clocksource_ops pbl_timer_nrf_grtc_cs_ops;
extern const struct pbl_clockevent_ops pbl_timer_nrf_grtc_ce_ops;
int pbl_timer_nrf_grtc_cs_init(const struct pbl_device *dev);
int pbl_timer_nrf_grtc_ce_init(const struct pbl_device *dev);
void pbl_timer_nrf_grtc_isr(const struct pbl_timer_nrf_grtc *grtc);

#define PBL_TIMER_NRF_GRTC__MIN_DELTA 2U
/** @endcond */

/**
 * @brief Define the clock source and clock event device of the GRTC.
 *
 * They are @c sym_cs and @c sym_ce.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Base address.
 * @param _irq Interrupt line of the core.
 * @param _clk Low-frequency clock, a struct pbl_clk, or PBL_CLK_NONE.
 */
#define PBL_TIMER_NRF_GRTC_DEFINE(sym, _name, _base, _irq, _clk)                              \
  extern const struct pbl_timer_nrf_grtc_cs sym##_cs_inst;                                    \
  extern const struct pbl_timer_nrf_grtc_ce sym##_ce_inst;                                    \
  static struct pbl_timer_nrf_grtc_state sym##_state;                                         \
  static const struct pbl_timer_nrf_grtc sym##_grtc = {                                       \
    .state = &sym##_state,                                                                    \
    .cs = &sym##_cs_inst.cs,                                                                  \
    .ce = &sym##_ce_inst.ce,                                                                  \
    .base = (_base),                                                                          \
    .irq = (_irq),                                                                            \
    .domain = (_irq) - PBL_SOC_IRQN_GRTC_0,                                                   \
    .clk = _clk,                                                                              \
  };                                                                                          \
  PBL_DEVICE_STATE_DEFINE(sym##_cs);                                                          \
  PBL_DEVICE_INSTANCE(sym##_cs, struct pbl_timer_nrf_grtc_cs, struct pbl_clocksource, cs) = { \
    .cs = PBL_CLOCKSOURCE_INIT(sym##_cs, _name, pbl_timer_nrf_grtc_cs_init, nullptr,          \
                               &pbl_timer_nrf_grtc_cs_ops, 32),                               \
    .grtc = &sym##_grtc,                                                                      \
  };                                                                                          \
  PBL_DEVICE_STATE_DEFINE(sym##_ce);                                                          \
  PBL_DEVICE_INSTANCE(sym##_ce, struct pbl_timer_nrf_grtc_ce, struct pbl_clockevent, ce) = {  \
    .ce = PBL_CLOCKEVENT_INIT(sym##_ce, _name, pbl_timer_nrf_grtc_ce_init, nullptr,           \
                              &pbl_timer_nrf_grtc_ce_ops, PBL_TIMER_NRF_GRTC__MIN_DELTA,      \
                              UINT32_MAX / 2U),                                               \
    .grtc = &sym##_grtc,                                                                      \
  };                                                                                          \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_TIMER_NRF_GRTC_IRQ_PRIO, pbl_timer_nrf_grtc_isr, &sym##_grtc, 0)

/** @} */
