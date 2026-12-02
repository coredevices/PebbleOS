/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/watchdog/driver.h>
#include <pbl/kernel/irq.h>

/**
 * @defgroup drivers_watchdog_nrf5 Nordic nRF5 watchdog
 * @ingroup drivers_watchdog
 * @brief WDT of the nRF52.
 *
 * The device starts the watchdog when it comes up, with a timeout of @c CONFIG_WATCHDOG_TIMEOUT_MS,
 * and enables the interrupt it raises just before the reset, which reports to the
 * pbl_watchdog_set_callback() subscriber. Nothing stops it once started but a reset, and its
 * configuration is fixed from then on: when the bootloader started it, its timeout stays.
 * @{
 */

/** @brief Driver state. */
struct pbl_watchdog_nrf5_state {
  /** Expiry callback. */
  pbl_watchdog_callback_t cb;
  /** Argument of @ref cb. */
  void *arg;
};

/** @brief Watchdog device. */
struct pbl_watchdog_nrf5 {
  /** Watchdog. */
  struct pbl_watchdog wdt;
  /** Driver state. */
  struct pbl_watchdog_nrf5_state *state;
  /** Registers. */
  uintptr_t base;
  /** Interrupt. */
  pbl_irq_t irq;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_watchdog_ops pbl_watchdog_nrf5_ops;
void pbl_watchdog_nrf5_irq_handler(const struct pbl_watchdog_nrf5 *wdt);
/** @endcond */

/**
 * @brief Define the watchdog device.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _irq Interrupt.
 */
#define PBL_WATCHDOG_NRF5_DEFINE(sym, _name, _base, _irq)                                 \
  PBL_WATCHDOG_STATE_DEFINE(sym);                                                         \
  static struct pbl_watchdog_nrf5_state sym##_nrf5_state;                                 \
  PBL_DEVICE_INSTANCE(sym, struct pbl_watchdog_nrf5, struct pbl_watchdog, wdt){           \
    .wdt = PBL_WATCHDOG_INIT(sym, _name, nullptr, &pbl_watchdog_nrf5_ops),                \
    .state = &sym##_nrf5_state,                                                           \
    .base = (_base),                                                                      \
    .irq = (_irq),                                                                        \
  };                                                                                      \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_WATCHDOG_NRF5_IRQ_PRIO, pbl_watchdog_nrf5_irq_handler, \
                      &sym##_inst, 0)

/** @} */
