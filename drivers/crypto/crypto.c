/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/crypto/driver.h>
#include <pbl/util/misc.h>

PBL_DEVICE_CLASS_DEFINE(pbl_crypto_class, "crypto");

int pbl_crypto_dev_init(const struct pbl_device *dev) {
  const struct pbl_crypto *crypto = PBL_CONTAINER_OF(dev, const struct pbl_crypto, dev);

  if (crypto->ops->init == nullptr) {
    return 0;
  }

  return crypto->ops->init(crypto);
}

size_t pbl_crypto_sha256_blocks(const struct pbl_crypto *crypto, uint32_t state[8],
                                const void *data, size_t nblocks) {
  if (!pbl_device_is_ready(&crypto->dev) || crypto->ops->sha256_blocks == nullptr) {
    return 0;
  }

  return crypto->ops->sha256_blocks(crypto, state, data, nblocks);
}

static size_t prv_aes_ecb(const struct pbl_crypto *crypto, bool encrypt, const uint8_t *key,
                          size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks) {
  if (!pbl_device_is_ready(&crypto->dev) || crypto->ops->aes_ecb == nullptr) {
    return 0;
  }

  return crypto->ops->aes_ecb(crypto, encrypt, key, key_len, out, in, nblocks);
}

size_t pbl_crypto_aes_ecb_encrypt(const struct pbl_crypto *crypto, const uint8_t *key,
                                  size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks) {
  return prv_aes_ecb(crypto, true, key, key_len, out, in, nblocks);
}

size_t pbl_crypto_aes_ecb_decrypt(const struct pbl_crypto *crypto, const uint8_t *key,
                                  size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks) {
  return prv_aes_ecb(crypto, false, key, key_len, out, in, nblocks);
}
