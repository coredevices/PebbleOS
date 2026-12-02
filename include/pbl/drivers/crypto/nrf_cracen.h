/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/crypto/driver.h>
#include <pbl/drivers/mfd/nrf_cracen.h>

/**
 * @defgroup drivers_crypto_nrf_cracen nRF54L CRACEN cipher and hash engine
 * @ingroup drivers_crypto
 * @brief SHA-256 and AES engines of the nRF54L CRACEN, a cell of its core.
 * @{
 */

/** @brief Crypto engine. */
struct pbl_crypto_nrf_cracen {
  /** Crypto engine, child of the CRACEN core. */
  struct pbl_crypto crypto;
  /** CRACEN core. */
  const struct pbl_mfd_nrf_cracen *cracen;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_crypto_ops pbl_crypto_nrf_cracen_ops;
/** @endcond */

/**
 * @brief Define the crypto engine.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _cracen CRACEN core.
 */
#define PBL_CRYPTO_NRF_CRACEN_DEFINE(sym, _name, _cracen)                               \
  PBL_CRYPTO_STATE_DEFINE(sym);                                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_crypto_nrf_cracen, struct pbl_crypto, crypto) {   \
    .crypto = PBL_CRYPTO_INIT(sym, _name, &(_cracen)->dev, &pbl_crypto_nrf_cracen_ops), \
    .cracen = (_cracen),                                                                \
  }

/** @} */
