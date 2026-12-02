/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/timer/driver.h>

/**
 * @defgroup drivers_timer_qemu QEMU timer
 * @ingroup drivers_timer
 * @brief Clock source on the 1 kHz counter of the QEMU RTC.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_timer_qemu {
  struct pbl_clocksource cs;
  uintptr_t base;
};

extern const struct pbl_clocksource_ops pbl_timer_qemu_ops;
int pbl_timer_qemu_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the clock source of a QEMU RTC.
 *
 * @param sym Symbol.
 * @param _name Name.
 * @param _base Base address.
 */
#define PBL_TIMER_QEMU_DEFINE(sym, _name, _base)                                                   \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_timer_qemu, struct pbl_clocksource, cs) {                    \
    .cs = PBL_CLOCKSOURCE_INIT(sym, _name, pbl_timer_qemu_init, nullptr, &pbl_timer_qemu_ops, 32), \
    .base = (_base),                                                                               \
  }

/** @} */
