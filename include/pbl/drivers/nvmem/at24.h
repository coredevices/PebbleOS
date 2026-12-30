/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/i2c.h>
#include <pbl/drivers/nvmem/driver.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_nvmem_at24 AT24
 * @ingroup drivers_nvmem
 * @brief @ref drivers_nvmem on an I2C EEPROM of the AT24 kind.
 *
 * Memories of up to 2 KiB take a byte of address, and the rest of it in their I2C address, so
 * they answer at as many addresses as blocks of 256 bytes they have. Larger ones take two bytes.
 * A write goes a page at a time; the memory does not answer while it stores one, so the driver
 * waits the 5 ms most take and then tries again for as long as that may take. Reads and writes
 * are serialized, so one is not mixed with another.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_nvmem_at24_state {
  struct pbl_mutex lock;
};
/** @endcond */

/** @brief AT24 EEPROM. */
struct pbl_nvmem_at24 {
  /** Memory, child of the I2C bus. */
  struct pbl_nvmem nvmem;
  /** I2C device, at the address of the first block. */
  struct pbl_i2c_dev i2c;
  /** Runtime state. */
  struct pbl_nvmem_at24_state *state;
  /** Most bytes a write takes, all in a page of that size. */
  uint16_t page_size;
  /** Writes are refused. */
  bool read_only;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_nvmem_ops pbl_nvmem_at24_ops;
int pbl_nvmem_at24_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define an AT24 EEPROM.
 *
 * @param sym Symbol of the memory.
 * @param _name Name.
 * @param _bus I2C bus.
 * @param _addr 7-bit address of the first block.
 * @param _size Size, in bytes.
 * @param _page_size Size of a page, in bytes; 1 writes a byte at a time.
 * @param _read_only Refuse writes.
 */
#define PBL_NVMEM_AT24_DEFINE(sym, _name, _bus, _addr, _size, _page_size, _read_only)           \
  static_assert((_page_size) > 0, "a page has a byte at least");                                \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                 \
  static struct pbl_nvmem_at24_state sym##_at24_state;                                          \
  PBL_DEVICE_INSTANCE(sym, struct pbl_nvmem_at24, struct pbl_nvmem, nvmem) = {                  \
    .nvmem = PBL_NVMEM_INIT(sym, _name, pbl_nvmem_at24_init, &(_bus)->dev, &pbl_nvmem_at24_ops, \
                            _size, 1U, 1U),                                                     \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                            \
    .state = &sym##_at24_state,                                                                 \
    .page_size = (_page_size),                                                                  \
    .read_only = (_read_only),                                                                  \
  }

/** @} */
