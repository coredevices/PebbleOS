/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/device.h>
#include <pbl/drivers/nvmem/driver.h>
#include <pbl/drivers/socinfo.h>

/**
 * @defgroup drivers_socinfo_driver SoC information device
 * @ingroup drivers_socinfo
 * @brief Interface for defining the SoC information device.
 *
 * The device is defined with PBL_SOCINFO_DEFINE() on the block holding the information.
 * @{
 */

/** @brief SoC information. */
struct pbl_socinfo {
  /** Device. */
  struct pbl_device dev;
  /** Cell of the unique ID. */
  struct pbl_nvmem_cell uid;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_socinfo_class;
/** @endcond */

/**
 * @brief Define the SoC information.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _nvmem Memory holding the information, its parent.
 * @param _uid Cell of the unique ID, from PBL_NVMEM_CELL().
 */
#define PBL_SOCINFO_DEFINE(sym, _name, _nvmem, _uid)                                       \
  PBL_DEVICE_STATE_DEFINE(sym);                                                            \
  const struct pbl_socinfo sym = {                                                         \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, nullptr, &(_nvmem)->dev, &pbl_socinfo_class), \
    .uid = _uid,                                                                           \
  };                                                                                       \
  PBL_DEVICE_REGISTER(sym, &sym.dev)

/** @} */
