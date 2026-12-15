/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/flash/driver.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/memc/driver.h>

/**
 * @defgroup drivers_flash_s29vs S29VS
 * @ingroup drivers_flash
 * @brief @ref drivers_flash driver for the Spansion S29VS parallel NOR flash.
 *
 * The flash is read through the memory window of the controller it is on, which sets up the bus
 * before the flash comes up. Its geometry comes from its CFI query structure. Small sectors, as
 * boot sectors, are erased together as one large sector. It reads in synchronous bursts when the
 * controller has burst reads for its window, at their clock and latency.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_flash_s29vs_data {
  struct pbl_flash_geometry geometry;
  struct {
    uint32_t end;
    uint32_t unit;
  } regions[4];
  uint8_t num_regions;
  uint32_t program_timeout_us;
  uint32_t erase_addr;
  uint32_t erase_end;
  bool erase_paused;
  bool erase_finished;
  int erase_result;
};

extern const struct pbl_flash_ops pbl_flash_s29vs_ops;
/** @endcond */

/** @brief S29VS flash. */
struct pbl_flash_s29vs {
  /** Flash. */
  struct pbl_flash flash;
  /** Memory controller. */
  const struct pbl_memc *memc;
  /** Memory window. */
  uintptr_t mem;
  /** Size of the memory window, in bytes. */
  uint32_t size;
  /** Reset line. */
  struct pbl_gpio reset;
  /** Runtime data. */
  struct pbl_flash_s29vs_data *data;
};

/**
 * @brief Define an S29VS flash.
 *
 * @param sym Symbol of the flash.
 * @param _name Name.
 * @param _memc Memory controller, which maps the flash.
 * @param _mem Memory window.
 * @param _size Size of the memory window, in bytes.
 * @param _reset Reset line, from PBL_GPIO().
 */
#define PBL_FLASH_S29VS_DEFINE(sym, _name, _memc, _mem, _size, _reset)                             \
  PBL_FLASH_STATE_DEFINE(sym);                                                                     \
  static struct pbl_flash_s29vs_data sym##_data;                                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_flash_s29vs, struct pbl_flash, flash) = {                    \
    .flash = PBL_FLASH_INIT(sym, _name, &(_memc)->dev, &pbl_flash_s29vs_ops, &sym##_data.geometry, \
                            nullptr, nullptr),                                                     \
    .memc = (_memc),                                                                               \
    .mem = (_mem),                                                                                 \
    .size = (_size),                                                                               \
    .reset = _reset,                                                                               \
    .data = &sym##_data,                                                                           \
  }

/** @} */
