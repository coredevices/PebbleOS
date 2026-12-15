/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/flash/driver.h>
#include <pbl/util/units.h>

/**
 * @defgroup drivers_flash_pac55xx PAC55XX flash
 * @ingroup drivers_flash
 * @brief @ref drivers_flash driver for the internal flash of the Qorvo PAC55XX, written through
 * its memory controller and read at its CPU address.
 *
 * The flash erases 1 KiB pages and programs 16-byte lines. The CPU cannot read it meanwhile:
 * interrupts stay locked while a page erases, up to 2 ms, or a few lines program. Programming
 * needs HCLK to divide to about 30 MHz.
 * @{
 */

/** @brief Internal flash. */
struct pbl_flash_pac55xx {
  /** Flash. */
  struct pbl_flash flash;
  /** Memory controller registers. */
  uintptr_t base;
  /** CPU address of the flash. */
  uintptr_t mem;
  /** HCLK, which the flash programs from. */
  struct pbl_clk clk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_flash_ops pbl_flash_pac55xx_ops;
/** @endcond */

/**
 * @brief Define the internal flash.
 *
 * @param sym Symbol of the flash.
 * @param _name Name.
 * @param _base Memory controller registers.
 * @param _clk HCLK, from PBL_CLK().
 * @param _mem CPU address of the flash.
 * @param _size Size of the flash, in bytes.
 */
#define PBL_FLASH_PAC55XX_DEFINE(sym, _name, _base, _clk, _mem, _size)                             \
  PBL_FLASH_STATE_DEFINE(sym);                                                                     \
  static const struct pbl_flash_geometry sym##_geometry = {                                        \
    .size = (_size),                                                                               \
    .page_size = PBL_KIB(1),                                                                       \
    .write_size = 16U,                                                                             \
    .sector_size = PBL_KIB(1),                                                                     \
    .subsector_size = PBL_KIB(1),                                                                  \
    .sector_erase_ms = 2U,                                                                         \
    .subsector_erase_ms = 2U,                                                                      \
  };                                                                                               \
  PBL_DEVICE_INSTANCE(sym, struct pbl_flash_pac55xx, struct pbl_flash, flash) = {                  \
    .flash = PBL_FLASH_INIT(sym, _name, nullptr, &pbl_flash_pac55xx_ops, &sym##_geometry, nullptr, \
                            nullptr),                                                              \
    .base = (_base),                                                                               \
    .mem = (_mem),                                                                                 \
    .clk = _clk,                                                                                   \
  }

/** @} */
