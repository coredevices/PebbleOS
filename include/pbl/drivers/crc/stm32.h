/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/crc/driver.h>

/**
 * @defgroup drivers_crc_stm32 STM32 CRC unit
 * @ingroup drivers_crc
 * @brief CRC unit of the STM32F7 and later.
 * @{
 */

/** @brief CRC unit. */
struct pbl_crc_stm32 {
  /** CRC unit. */
  struct pbl_crc crc;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_crc_ops pbl_crc_stm32_ops;
/** @endcond */

/**
 * @brief Define the CRC unit.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 */
#define PBL_CRC_STM32_DEFINE(sym, _name, _base, _clk)                     \
  PBL_CRC_STATE_DEFINE(sym);                                              \
  PBL_DEVICE_INSTANCE(sym, struct pbl_crc_stm32, struct pbl_crc, crc) = { \
    .crc = PBL_CRC_INIT(sym, _name, nullptr, &pbl_crc_stm32_ops),         \
    .base = (_base),                                                      \
    .clk = _clk,                                                          \
  }

/** @} */
