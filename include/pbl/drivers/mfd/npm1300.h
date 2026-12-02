/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/mfd/driver.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/reboot.h>
#include <pbl/util/misc.h>

/**
 * @defgroup drivers_mfd_npm1300 nPM1300
 * @ingroup drivers
 * @brief Nordic nPM1300 PMIC core.
 *
 * The core is a struct pbl_mfd_npm1300 device on its I2C bus. It owns the register access, under a
 * lock so its cells cannot interleave read-modify-write sequences, and brings its cells up from
 * its init. Each cell is a child device in its own subsystem: the charger
 * (@ref drivers_charger), the GPIO port (@ref drivers_gpio_npm1300) and one regulator per
 * rail (@ref drivers_regulator_npm1300).
 *
 * As the system power controller, the core cuts the power of the system for pbl_power_cut() by
 * entering ship mode, which a button press or VBUS ends. The cut is refused while VBUS is present.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_mfd_npm1300_state {
  struct pbl_mutex lock;
};
/** @endcond */

/** @brief nPM1300 core. */
struct pbl_mfd_npm1300 {
  /** Device, child of the I2C bus. */
  struct pbl_device dev;
  /** I2C device. */
  struct pbl_i2c_dev i2c;
  /** Runtime state. */
  struct pbl_mfd_npm1300_state *state;
  /** Whether it cuts the power of the system. */
  bool system_power_controller;
};

/** @cond INTERNAL_HIDDEN */
int pbl_mfd_npm1300_init(const struct pbl_device *dev);
int pbl_mfd_npm1300_power_cut_check(void *user_data);
void pbl_mfd_npm1300_power_cut(enum pbl_sys_off_mode mode, void *user_data);
/** @endcond */

/**
 * @brief Define the core.
 *
 * @param sym Symbol of the core.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _system_power_controller Whether it cuts the power of the system.
 */
#define PBL_MFD_NPM1300_DEFINE(sym, _bus, _addr, _system_power_controller)                         \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  static struct pbl_mfd_npm1300_state sym##_npm1300_state;                                         \
  const struct pbl_mfd_npm1300 sym = {                                                             \
    .dev =                                                                                         \
        PBL_DEVICE_INIT_CLASS(sym, "npm1300", pbl_mfd_npm1300_init, &(_bus)->dev, &pbl_mfd_class), \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                               \
    .state = &sym##_npm1300_state,                                                                 \
    .system_power_controller = (_system_power_controller),                                         \
  };                                                                                               \
  PBL_DEVICE_REGISTER(sym, &sym.dev);                                                              \
  PBL_SYS_OFF_POWER_CUT_HANDLER_DEFINE(sym##_power_cut, PBL_SYS_OFF_PRIO_DEFAULT,                  \
                                       pbl_mfd_npm1300_power_cut_check, pbl_mfd_npm1300_power_cut, \
                                       (void *)&sym)

/**
 * @brief Get the core a cell belongs to.
 *
 * @param cell Cell device, a child of the core.
 * @return Core.
 */
static inline const struct pbl_mfd_npm1300 *pbl_mfd_npm1300_from_cell(
    const struct pbl_device *cell) {
  return PBL_CONTAINER_OF(cell->parent, const struct pbl_mfd_npm1300, dev);
}

/**
 * @brief Lock the registers, around a read-modify-write sequence.
 *
 * Single accesses lock on their own.
 *
 * @param pmic Core.
 */
void pbl_mfd_npm1300_lock(const struct pbl_mfd_npm1300 *pmic);

/**
 * @brief Unlock the registers.
 *
 * @param pmic Core.
 */
void pbl_mfd_npm1300_unlock(const struct pbl_mfd_npm1300 *pmic);

/**
 * @brief Read a register.
 *
 * @param pmic Core.
 * @param reg Register address.
 * @param[out] val Register value.
 * @return 0 on success, or a negative errno.
 */
int pbl_mfd_npm1300_read(const struct pbl_mfd_npm1300 *pmic, uint16_t reg, uint8_t *val);

/**
 * @brief Write a register.
 *
 * @param pmic Core.
 * @param reg Register address.
 * @param val Value.
 * @return 0 on success, or a negative errno.
 */
int pbl_mfd_npm1300_write(const struct pbl_mfd_npm1300 *pmic, uint16_t reg, uint8_t val);

/** @} */
