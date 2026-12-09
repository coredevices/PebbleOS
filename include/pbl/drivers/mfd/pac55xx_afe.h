/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/mfd/driver.h>
#include <pbl/drivers/spi.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/reboot.h>
#include <pbl/util/misc.h>

/**
 * @defgroup drivers_mfd_pac55xx_afe PAC55XX analog front end
 * @ingroup drivers
 * @brief Qorvo PAC55XX configurable analog front end core.
 *
 * The core is a struct pbl_mfd_pac55xx_afe device on the SPI SOC bus. It owns the register access,
 * under a lock so its cells cannot interleave read-modify-write sequences, and brings its cells up
 * from its init.
 *
 * As the system power controller, the core powers the system off for pbl_power_off() by entering
 * hibernate mode, which cuts the power of the MCU. With a push button, a press on AIO6 wakes the
 * system, which boots from reset; otherwise only a power cycle does.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_mfd_pac55xx_afe_state {
  struct pbl_mutex lock;
};
/** @endcond */

/** @brief PAC55XX analog front end core. */
struct pbl_mfd_pac55xx_afe {
  /** Device, child of the SPI bus. */
  struct pbl_device dev;
  /** SPI device. */
  struct pbl_spi_dev spi;
  /** Runtime state. */
  struct pbl_mfd_pac55xx_afe_state *state;
  /** Whether it powers the system off. */
  bool system_power_controller;
  /** Whether AIO6 takes a push button, which wakes the system from hibernate mode. */
  bool push_button;
};

/** @cond INTERNAL_HIDDEN */
int pbl_mfd_pac55xx_afe_init(const struct pbl_device *dev);
void pbl_mfd_pac55xx_afe_power_off(enum pbl_sys_off_mode mode, void *user_data);
/** @endcond */

/**
 * @brief Define the core.
 *
 * @param sym Symbol of the core.
 * @param _name Name.
 * @param _bus SPI bus.
 * @param _cs Chip select index.
 * @param _max_hz Maximum clock frequency, in Hz.
 * @param _system_power_controller Whether it powers the system off.
 * @param _push_button Whether AIO6 takes a push button.
 */
#define PBL_MFD_PAC55XX_AFE_DEFINE(sym, _name, _bus, _cs, _max_hz, _system_power_controller,       \
                                   _push_button)                                                   \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  static struct pbl_mfd_pac55xx_afe_state sym##_pac55xx_afe_state;                                 \
  const struct pbl_mfd_pac55xx_afe sym = {                                                         \
    .dev =                                                                                         \
        PBL_DEVICE_INIT_CLASS(sym, _name, pbl_mfd_pac55xx_afe_init, &(_bus)->dev, &pbl_mfd_class), \
    .spi = PBL_SPI_DEV(_bus, _cs, _max_hz, PBL_SPI_MODE_0),                                        \
    .state = &sym##_pac55xx_afe_state,                                                             \
    .system_power_controller = (_system_power_controller),                                         \
    .push_button = (_push_button),                                                                 \
  };                                                                                               \
  PBL_DEVICE_REGISTER(sym, &sym.dev);                                                              \
  PBL_SYS_OFF_HANDLER_DEFINE(sym##_power_off, PBL_SYS_OFF_POWER_OFF, PBL_SYS_OFF_PRIO_DEFAULT,     \
                             pbl_mfd_pac55xx_afe_power_off, (void *)&sym)

/**
 * @brief Get the core a cell belongs to.
 *
 * @param cell Cell device, a child of the core.
 * @return Core.
 */
static inline const struct pbl_mfd_pac55xx_afe *pbl_mfd_pac55xx_afe_from_cell(
    const struct pbl_device *cell) {
  return PBL_CONTAINER_OF(cell->parent, const struct pbl_mfd_pac55xx_afe, dev);
}

/**
 * @brief Lock the registers, around a read-modify-write sequence.
 *
 * Single accesses lock on their own.
 *
 * @param afe Core.
 */
void pbl_mfd_pac55xx_afe_lock(const struct pbl_mfd_pac55xx_afe *afe);

/**
 * @brief Unlock the registers.
 *
 * @param afe Core.
 */
void pbl_mfd_pac55xx_afe_unlock(const struct pbl_mfd_pac55xx_afe *afe);

/**
 * @brief Read a register.
 *
 * @param afe Core.
 * @param reg Register address.
 * @param[out] val Register value.
 * @return 0 on success, or a negative errno.
 */
int pbl_mfd_pac55xx_afe_read(const struct pbl_mfd_pac55xx_afe *afe, uint8_t reg, uint8_t *val);

/**
 * @brief Write a register.
 *
 * @param afe Core.
 * @param reg Register address.
 * @param val Value.
 * @return 0 on success, or a negative errno.
 */
int pbl_mfd_pac55xx_afe_write(const struct pbl_mfd_pac55xx_afe *afe, uint8_t reg, uint8_t val);

/** @} */
