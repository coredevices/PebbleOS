/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/crypto/driver.h>

/**
 * @defgroup drivers_crypto_stm32l5 ST STM32L5 AES coprocessor
 * @ingroup drivers_crypto
 * @brief AES coprocessor of the STM32L5.
 * @{
 */

/** @brief AES coprocessor. */
struct pbl_crypto_stm32l5 {
  /** Crypto engine. */
  struct pbl_crypto crypto;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_crypto_ops pbl_crypto_stm32l5_ops;
/** @endcond */

/**
 * @brief Define the AES coprocessor.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 */
#define PBL_CRYPTO_STM32L5_DEFINE(sym, _name, _base, _clk)                           \
  PBL_CRYPTO_STATE_DEFINE(sym);                                                      \
  PBL_DEVICE_INSTANCE(sym, struct pbl_crypto_stm32l5, struct pbl_crypto, crypto) = { \
    .crypto = PBL_CRYPTO_INIT(sym, _name, nullptr, &pbl_crypto_stm32l5_ops),         \
    .base = (_base),                                                                 \
    .clk = _clk,                                                                     \
  }

/** @} */
