/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/regulator/driver.h>

/**
 * @defgroup drivers_regulator_sf32lb52_pmuc SF32LB52 PMUC regulators
 * @ingroup drivers_regulator
 * @brief @ref drivers_regulator driver for the regulators of the SF32LB52 PMUC.
 *
 * LDO18 supplies the memory in the package through VDD_SIP, on boards that do not supply that
 * pin themselves. Disabled, it can pull its output down: a board whose own supply drives the pin
 * leaves that off. LDO2 and LDO3 supply peripherals of the board, at 3.3 V, through VDD33_VOUT1
 * and VDD33_VOUT2.
 * @{
 */

/** @brief Regulators. */
enum pbl_regulator_sf32lb52_pmuc_id {
  /** 1.8 V LDO of the package memory. */
  PBL_REGULATOR_SF32LB52_PMUC_LDO18,
  /** 3.3 V LDO of the peripherals of the board, on VDD33_VOUT1. */
  PBL_REGULATOR_SF32LB52_PMUC_LDO2,
  /** 3.3 V LDO of the peripherals of the board, on VDD33_VOUT2. */
  PBL_REGULATOR_SF32LB52_PMUC_LDO3,
};

/** @brief SF32LB52 PMUC regulator. */
struct pbl_regulator_sf32lb52_pmuc {
  /** Regulator. */
  struct pbl_regulator reg;
  /** PMUC base address. */
  uintptr_t base;
  /** Which one. */
  enum pbl_regulator_sf32lb52_pmuc_id id;
  /** Pull the output down while disabled. */
  bool pull_down;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_regulator_ops pbl_regulator_sf32lb52_pmuc_ops;
/** @endcond */

/**
 * @brief Define an SF32LB52 PMUC regulator.
 *
 * @param sym Symbol of the regulator.
 * @param _name Name.
 * @param _base PMUC base address.
 * @param _id Which one, a @ref pbl_regulator_sf32lb52_pmuc_id.
 * @param _pull_down Pull the output down while disabled.
 * @param _enable_time_us Time from switching on until the rail is up, in microseconds.
 * @param _always_on Switched on at init and never off.
 */
#define PBL_REGULATOR_SF32LB52_PMUC_DEFINE(sym, _name, _base, _id, _pull_down, _enable_time_us, \
                                           _always_on)                                          \
  PBL_REGULATOR_STATE_DEFINE(sym);                                                              \
  PBL_DEVICE_INSTANCE(sym, struct pbl_regulator_sf32lb52_pmuc, struct pbl_regulator, reg) = {   \
    .reg = PBL_REGULATOR_INIT(sym, _name, nullptr, &pbl_regulator_sf32lb52_pmuc_ops,            \
                              _enable_time_us, _always_on),                                     \
    .base = (_base),                                                                            \
    .id = (_id),                                                                                \
    .pull_down = (_pull_down),                                                                  \
  }

/** @} */
