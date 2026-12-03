/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/rtc/driver.h>

/**
 * @defgroup drivers_rtc_qemu QEMU
 * @ingroup drivers_rtc
 * @brief QEMU RTC, following the host clock.
 * @{
 */

/** @brief QEMU RTC. */
struct pbl_rtc_qemu {
  /** RTC. */
  struct pbl_rtc rtc;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rtc_ops pbl_rtc_qemu_ops;
int pbl_rtc_qemu_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define a QEMU RTC.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 */
#define PBL_RTC_QEMU_DEFINE(sym, _name, _base)                                      \
  PBL_DEVICE_STATE_DEFINE(sym);                                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rtc_qemu, struct pbl_rtc, rtc) {              \
    .rtc = PBL_RTC_INIT(sym, _name, pbl_rtc_qemu_init, nullptr, &pbl_rtc_qemu_ops), \
    .base = (_base),                                                                \
  }

/** @} */
