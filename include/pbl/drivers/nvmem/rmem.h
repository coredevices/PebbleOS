/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/nvmem/driver.h>

/**
 * @defgroup drivers_nvmem_rmem Reserved memory
 * @ingroup drivers_nvmem
 * @brief @ref drivers_nvmem provider of a reserved RAM region, which survives a reset.
 *
 * The region a Core Devices bootloader keeps holds 31 words followed by a CRC32 of them, which
 * every write updates. A region whose CRC does not hold, as after a power-on, reads as zeros.
 * @{
 */

/** @brief Reserved memory. */
struct pbl_nvmem_rmem {
  /** NVMEM provider. */
  struct pbl_nvmem nvmem;
  /** Region. */
  uintptr_t base;
  /** Whether a CRC32 follows the data. */
  bool crc;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_nvmem_ops pbl_nvmem_rmem_ops;
int pbl_nvmem_rmem_init(const struct pbl_device *dev);
/** @endcond */

/** Size of the data of a Core Devices bootloader region, in bytes. */
#define PBL_NVMEM_RMEM_BOOTLOADER_SIZE (31U * sizeof(uint32_t))

/**
 * @brief Define a reserved memory region.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base Region.
 * @param _size Size of the region, in bytes.
 * @param _crc Whether it is a Core Devices bootloader region.
 */
#define PBL_NVMEM_RMEM_DEFINE(sym, _name, _base, _size, _crc)                                    \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                  \
  static_assert(!(_crc) || (_size) >= PBL_NVMEM_RMEM_BOOTLOADER_SIZE + sizeof(uint32_t));        \
  extern const struct pbl_nvmem_rmem sym##_inst;                                                 \
  PBL_DEVICE_EARLY(sym##_inst, &sym##_inst.nvmem.dev);                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_nvmem_rmem, struct pbl_nvmem, nvmem) {                     \
    .nvmem = PBL_NVMEM_INIT(sym, _name, pbl_nvmem_rmem_init, nullptr, &pbl_nvmem_rmem_ops,       \
                            (_crc) ? PBL_NVMEM_RMEM_BOOTLOADER_SIZE : (_size), sizeof(uint32_t), \
                            sizeof(uint32_t)),                                                   \
    .base = (_base), .crc = (_crc),                                                              \
  }

/** @} */
