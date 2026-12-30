/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/mfd/max14690.h>
#include <pbl/drivers/regulator/driver.h>

/**
 * @defgroup drivers_regulator_max14690 MAX14690 regulators
 * @ingroup drivers_regulator
 * @brief LDO rails of the Maxim MAX14690, switched on and off with the voltage and mode they
 * have.
 * @{
 */

/** @brief MAX14690 rails. */
enum pbl_regulator_max14690_rail {
  /** LDO1. */
  PBL_REGULATOR_MAX14690_LDO1,
  /** LDO2. */
  PBL_REGULATOR_MAX14690_LDO2,
  /** LDO3. */
  PBL_REGULATOR_MAX14690_LDO3,
};

/** @brief MAX14690 rail. */
struct pbl_regulator_max14690 {
  /** Regulator, child of the core. */
  struct pbl_regulator reg;
  /** Rail. */
  enum pbl_regulator_max14690_rail rail;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_regulator_ops pbl_regulator_max14690_ops;
/** @endcond */

/**
 * @brief Define a rail of a MAX14690.
 *
 * @param sym Symbol of the rail.
 * @param _name Name.
 * @param _pmic Core, from PBL_MFD_MAX14690_DEFINE().
 * @param _rail Rail, an enum pbl_regulator_max14690_rail.
 * @param _enable_time_us Time from switching on until the rail is up, in microseconds.
 * @param _always_on Switched on at init and never off.
 */
#define PBL_REGULATOR_MAX14690_DEFINE(sym, _name, _pmic, _rail, _enable_time_us, _always_on) \
  PBL_REGULATOR_STATE_DEFINE(sym);                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_regulator_max14690, struct pbl_regulator, reg) = {     \
    .reg = PBL_REGULATOR_INIT(sym, _name, &(_pmic)->dev, &pbl_regulator_max14690_ops,        \
                              _enable_time_us, _always_on),                                  \
    .rail = (_rail),                                                                         \
  }

/** @} */
