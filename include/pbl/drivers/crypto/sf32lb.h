/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/crypto/driver.h>

/**
 * @defgroup drivers_crypto_sf32lb SiFli SF32LB AES and hash accelerator
 * @ingroup drivers_crypto
 * @brief AES and hash units of the SF32LB52 crypto engine, and AES unit of the SF32LB58 one.
 * @{
 */

/** @brief Crypto engine. */
struct pbl_crypto_sf32lb {
  /** Crypto engine. */
  struct pbl_crypto crypto;
  /** Registers. */
  uintptr_t base;
  /** Clock. */
  struct pbl_clk clk;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_crypto_ops pbl_crypto_sf32lb_ops;
extern const struct pbl_crypto_ops pbl_crypto_sf32lb58_ops;
/** @endcond */

/**
 * @brief Define the crypto engine.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _clk Clock, from PBL_CLK().
 */
#define PBL_CRYPTO_SF32LB_DEFINE(sym, _name, _base, _clk)                           \
  PBL_CRYPTO_STATE_DEFINE(sym);                                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_crypto_sf32lb, struct pbl_crypto, crypto) = { \
    .crypto = PBL_CRYPTO_INIT(sym, _name, nullptr, &pbl_crypto_sf32lb_ops),         \
    .base = (_base),                                                                \
    .clk = _clk,                                                                    \
  }

/**
 * @brief Define the SF32LB58 crypto engine, as for PBL_CRYPTO_SF32LB_DEFINE().
 */
#define PBL_CRYPTO_SF32LB58_DEFINE(sym, _name, _base, _clk)                         \
  PBL_CRYPTO_STATE_DEFINE(sym);                                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_crypto_sf32lb, struct pbl_crypto, crypto) = { \
    .crypto = PBL_CRYPTO_INIT(sym, _name, nullptr, &pbl_crypto_sf32lb58_ops),       \
    .base = (_base),                                                                \
    .clk = _clk,                                                                    \
  }

/** @} */
