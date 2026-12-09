/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/nvmem.h>
#include <pbl/drivers/reboot_mode/driver.h>

/**
 * @defgroup drivers_reboot_mode_nvmem NVMEM
 * @ingroup drivers_reboot_mode
 * @brief Reboot mode recorded in a cell of a non-volatile memory, of up to 4 bytes, as a
 * little-endian number.
 * @{
 */

/** @brief NVMEM reboot mode. */
struct pbl_reboot_mode_nvmem {
  /** Reboot mode. */
  struct pbl_reboot_mode rm;
  /** Cell holding the magic number. */
  struct pbl_nvmem_cell cell;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_reboot_mode_ops pbl_reboot_mode_nvmem_ops;
/** @endcond */

/**
 * @brief Define an NVMEM reboot mode.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _cell Cell, from PBL_NVMEM_CELL().
 * @param ... Modes, as struct pbl_reboot_mode_entry initializers.
 */
#define PBL_REBOOT_MODE_NVMEM_DEFINE(sym, _name, _cell, ...)                          \
  PBL_REBOOT_MODE_STATE_DEFINE(sym, __VA_ARGS__);                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_reboot_mode_nvmem, struct pbl_reboot_mode, rm){ \
    .rm = PBL_REBOOT_MODE_INIT(sym, _name, nullptr, &pbl_reboot_mode_nvmem_ops),      \
    .cell = _cell,                                                                    \
  };                                                                                  \
  PBL_REBOOT_MODE_HANDLER_DEFINE(sym)

/** @} */
