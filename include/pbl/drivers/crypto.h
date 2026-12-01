/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_crypto Crypto
 * @ingroup drivers
 * @brief Crypto engine class, used by @ref crypto.
 *
 * A crypto engine is a struct pbl_crypto device. Drivers implementing SHA-256 select
 * @c CRYPTO_SHA256_HW_ACCEL, those implementing AES select @c CRYPTO_AES_HW_ACCEL.
 *
 * Each function processes a prefix of the blocks and returns how many. It processes none when
 * the engine cannot take the request, before it is ready or for any other reason; the crypto
 * subsystem processes whatever is left in software.
 * @{
 */

struct pbl_crypto;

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

/** @brief The board's crypto engine. */
extern const struct pbl_crypto *const CRYPTO;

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

/**
 * @brief Compress blocks into a SHA-256 chaining value, without padding.
 *
 * @param crypto Crypto engine.
 * @param[in,out] state Chaining value, H0 to H7.
 * @param data Blocks to hash.
 * @param nblocks Number of 64-byte blocks in @p data.
 * @return Number of blocks processed; @p state reflects exactly those.
 */
size_t pbl_crypto_sha256_blocks(const struct pbl_crypto *crypto, uint32_t state[8],
                                const void *data, size_t nblocks);

/**
 * @brief Encrypt with AES in ECB mode.
 *
 * @param crypto Crypto engine.
 * @param key Key.
 * @param key_len Length of @p key in bytes: 16, 24 or 32.
 * @param[out] out Ciphertext, which may be @p in.
 * @param in Plaintext.
 * @param nblocks Number of 16-byte blocks in @p in.
 * @return Number of blocks processed.
 */
size_t pbl_crypto_aes_ecb_encrypt(const struct pbl_crypto *crypto, const uint8_t *key,
                                  size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks);

/**
 * @brief Decrypt with AES in ECB mode.
 *
 * @param crypto Crypto engine.
 * @param key Key.
 * @param key_len Length of @p key in bytes: 16, 24 or 32.
 * @param[out] out Plaintext, which may be @p in.
 * @param in Ciphertext.
 * @param nblocks Number of 16-byte blocks in @p in.
 * @return Number of blocks processed.
 */
size_t pbl_crypto_aes_ecb_decrypt(const struct pbl_crypto *crypto, const uint8_t *key,
                                  size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks);

/** @} */
