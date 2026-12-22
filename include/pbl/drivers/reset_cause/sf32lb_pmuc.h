/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset_cause/driver.h>

/**
 * @defgroup drivers_reset_cause_sf32lb_pmuc SiFli SF32LB PMUC
 * @ingroup drivers_reset_cause
 * @brief Wake and reset sources latched by the PMUC of the SF32LB52, SF32LB57 and SF32LB58.
 * @{
 */

/** @brief SiFli SF32LB PMUC reset cause. */
struct pbl_reset_cause_sf32lb_pmuc {
  /** Reset cause. */
  struct pbl_reset_cause rc;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reset_cause_ops pbl_reset_cause_sf32lb_pmuc_ops;
/** @endcond */

/**
 * @brief Define a SiFli SF32LB PMUC reset cause.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers of the block.
 */
#define PBL_RESET_CAUSE_SF32LB_PMUC_DEFINE(sym, _name, _base)                                  \
  PBL_RESET_CAUSE_STATE_DEFINE(sym);                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reset_cause_sf32lb_pmuc, struct pbl_reset_cause, rc) = { \
    .rc = PBL_RESET_CAUSE_INIT(sym, _name, nullptr, &pbl_reset_cause_sf32lb_pmuc_ops),         \
    .base = (_base),                                                                           \
  }

/** @} */
