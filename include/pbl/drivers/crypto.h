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

/** @brief The board's crypto engine. */
extern const struct pbl_crypto *const CRYPTO;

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
