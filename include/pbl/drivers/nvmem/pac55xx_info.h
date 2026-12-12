/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/nvmem/driver.h>

/**
 * @defgroup drivers_nvmem_pac55xx_info PAC55XX information pages
 * @ingroup drivers_nvmem
 * @brief @ref drivers_nvmem provider of the information pages of the PAC55XX flash, INFO-1 and
 * INFO-2: the unique ID, and the factory trims of the clocks and the analog blocks. Read only.
 * @{
 */

/** @brief Information pages. */
struct pbl_nvmem_pac55xx_info {
  /** NVMEM provider. */
  struct pbl_nvmem nvmem;
  /** Pages. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_nvmem_ops pbl_nvmem_pac55xx_info_ops;
extern const struct pbl_nvmem pbl_nvmem_pac55xx_info;
/** @endcond */

/**
 * @brief Define the information pages.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _base Pages.
 * @param _size Size of the pages, in bytes.
 */
#define PBL_NVMEM_PAC55XX_INFO_DEFINE(sym, _name, _base, _size)                                   \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_nvmem_pac55xx_info, struct pbl_nvmem, nvmem) {              \
    .nvmem =                                                                                      \
        PBL_NVMEM_INIT(sym, _name, nullptr, nullptr, &pbl_nvmem_pac55xx_info_ops, _size, 1U, 1U), \
    .base = (_base),                                                                              \
  }

/** Information pages. */
#define PAC55XX_INFO (&pbl_nvmem_pac55xx_info)

/** @} */
