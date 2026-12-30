/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/mfd/driver.h>
#include <pbl/util/misc.h>

/**
 * @defgroup drivers_mfd_max14690 MAX14690
 * @ingroup drivers_mfd
 * @brief Core of the Maxim MAX14690 PMIC: register access for its cells.
 * @{
 */

/** @brief Input of the monitor multiplexer, given on the MON pin. */
enum pbl_mfd_max14690_mon {
  /** None, MON pulled down. */
  PBL_MFD_MAX14690_MON_OFF,
  /** The battery. */
  PBL_MFD_MAX14690_MON_BAT,
  /** The system rail. */
  PBL_MFD_MAX14690_MON_SYS,
  /** Buck 1. */
  PBL_MFD_MAX14690_MON_BUCK1,
  /** Buck 2. */
  PBL_MFD_MAX14690_MON_BUCK2,
  /** LDO1. */
  PBL_MFD_MAX14690_MON_LDO1,
  /** LDO2. */
  PBL_MFD_MAX14690_MON_LDO2,
  /** LDO3. */
  PBL_MFD_MAX14690_MON_LDO3,
};

/** @brief MAX14690 core. */
struct pbl_mfd_max14690 {
  /** Device, child of the I2C bus. */
  struct pbl_device dev;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
};

/** @cond INTERNAL_HIDDEN */
int pbl_mfd_max14690_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the core of a MAX14690.
 *
 * @param sym Symbol of the core.
 * @param _bus I2C bus.
 * @param _addr I2C address.
 */
#define PBL_MFD_MAX14690_DEFINE(sym, _bus, _addr)                                      \
  PBL_DEVICE_STATE_DEFINE(sym);                                                        \
  const struct pbl_mfd_max14690 sym = {                                                \
    .dev = PBL_DEVICE_INIT_CLASS(sym, "max14690", pbl_mfd_max14690_init, &(_bus)->dev, \
                                 &pbl_mfd_class),                                      \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                   \
  };                                                                                   \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

/**
 * @brief Get the core of a cell.
 *
 * @param cell Device of the cell, a child of the core.
 * @return Core.
 */
static inline const struct pbl_mfd_max14690 *pbl_mfd_max14690_from_cell(
    const struct pbl_device *cell) {
  return PBL_CONTAINER_OF(cell->parent, const struct pbl_mfd_max14690, dev);
}

/**
 * @brief Read a register.
 *
 * @param pmic Core.
 * @param reg Register.
 * @param[out] val Value.
 * @return 0 or a negative errno.
 */
int pbl_mfd_max14690_read(const struct pbl_mfd_max14690 *pmic, uint8_t reg, uint8_t *val);

/**
 * @brief Change bits of a register.
 *
 * Cells change registers with the lock of their own device held: no two touch the same register.
 *
 * @param pmic Core.
 * @param reg Register.
 * @param mask Bits to change.
 * @param val New value of the bits.
 * @return 0 or a negative errno.
 */
int pbl_mfd_max14690_update(const struct pbl_mfd_max14690 *pmic, uint8_t reg, uint8_t mask,
                            uint8_t val);

/**
 * @brief Select what the monitor multiplexer gives on the MON pin.
 *
 * @param pmic Core.
 * @param input Input.
 * @param divider What the input is divided by, 1 to 4.
 * @retval 0 Success.
 * @retval -EINVAL Invalid divider.
 * @return Another negative errno on a bus error.
 */
int pbl_mfd_max14690_mon_select(const struct pbl_mfd_max14690 *pmic,
                                enum pbl_mfd_max14690_mon input, uint8_t divider);

/** @} */
