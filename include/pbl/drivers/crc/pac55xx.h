/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/crc/driver.h>

/**
 * @defgroup drivers_crc_pac55xx Qorvo PAC55XX CRC unit
 * @ingroup drivers_crc
 * @brief CRC unit of the PAC55XX, which computes CRC-16/XMODEM.
 * @{
 */

/** @brief CRC unit. */
struct pbl_crc_pac55xx {
  /** CRC unit. */
  struct pbl_crc crc;
  /** Registers. */
  uintptr_t base;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_crc_ops pbl_crc_pac55xx_ops;
/** @endcond */

/**
 * @brief Define the CRC unit.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 */
#define PBL_CRC_PAC55XX_DEFINE(sym, _name, _base)                           \
  PBL_CRC_STATE_DEFINE(sym);                                                \
  PBL_DEVICE_INSTANCE(sym, struct pbl_crc_pac55xx, struct pbl_crc, crc) = { \
    .crc = PBL_CRC_INIT(sym, _name, nullptr, &pbl_crc_pac55xx_ops),         \
    .base = (_base),                                                        \
  }

/** @} */
