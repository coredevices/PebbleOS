/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/crypto.h>

/**
 * @defgroup drivers_crypto_driver Crypto engine drivers
 * @ingroup drivers_crypto
 * @brief Interface for crypto engine drivers.
 *
 * A driver embeds a struct pbl_crypto in its instance, sets it up with PBL_CRYPTO_STATE_DEFINE()
 * and PBL_CRYPTO_INIT(), and implements the struct pbl_crypto_ops the class calls.
 * @{
 */

/** @brief Crypto engine driver operations. */
struct pbl_crypto_ops {
  /** Optional. Bring the hardware up. */
  int (*init)(const struct pbl_crypto *crypto);
  /** Optional. Compress blocks into a SHA-256 chaining value, see pbl_crypto_sha256_blocks(). */
  size_t (*sha256_blocks)(const struct pbl_crypto *crypto, uint32_t state[8], const void *data,
                          size_t nblocks);
  /** Optional. Encrypt or decrypt AES blocks in ECB mode, see pbl_crypto_aes_ecb_encrypt(). */
  size_t (*aes_ecb)(const struct pbl_crypto *crypto, bool encrypt, const uint8_t *key,
                    size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks);
};

/** @brief Crypto engine. */
struct pbl_crypto {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_crypto_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_crypto_class;
int pbl_crypto_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a crypto engine.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_CRYPTO_STATE_DEFINE(sym) PBL_DEVICE_STATE_DEFINE(sym)

/**
 * @brief Initialize a struct pbl_crypto.
 *
 * @param sym Symbol of the instance, as passed to PBL_CRYPTO_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_CRYPTO_INIT(sym, _name, _parent, _ops)                                             \
  {                                                                                            \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_crypto_dev_init, _parent, &pbl_crypto_class), \
    .ops = (_ops),                                                                             \
  }

/** @} */
