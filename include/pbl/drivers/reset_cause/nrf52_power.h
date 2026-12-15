/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset_cause/driver.h>

/**
 * @defgroup drivers_reset_cause_nrf52_power Nordic nRF52 POWER
 * @ingroup drivers_reset_cause
 * @brief Reset reason latched by the POWER block of the nRF52.
 * @{
 */

/** @brief Nordic nRF52 POWER reset cause. */
struct pbl_reset_cause_nrf52_power {
  /** Reset cause. */
  struct pbl_reset_cause rc;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_cause_ops pbl_reset_cause_nrf52_power_ops;
/** @endcond */

/**
 * @brief Define a Nordic nRF52 POWER reset cause.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers of the block.
 */
#define PBL_RESET_CAUSE_NRF52_POWER_DEFINE(sym, _name, _base)                                  \
  PBL_RESET_CAUSE_STATE_DEFINE(sym);                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reset_cause_nrf52_power, struct pbl_reset_cause, rc) = { \
    .rc = PBL_RESET_CAUSE_INIT(sym, _name, nullptr, &pbl_reset_cause_nrf52_power_ops),         \
    .base = (_base),                                                                           \
  }

/** @} */
