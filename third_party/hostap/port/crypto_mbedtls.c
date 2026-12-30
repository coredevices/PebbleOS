/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <mbedtls/aes.h>
#include <mbedtls/md5.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>

// clang-format off
#include "includes.h"

#include "common.h"
#include "crypto/aes.h"
#include "crypto/crypto.h"
#include "crypto/md5.h"
#include "crypto/sha1.h"
#include "crypto/sha256.h"
// clang-format on

int md5_vector(size_t num_elem, const u8 *addr[], const size_t *len, u8 *mac) {
  mbedtls_md5_context ctx;
  int ret;

  mbedtls_md5_init(&ctx);
  ret = mbedtls_md5_starts(&ctx);
  for (size_t i = 0U; ret == 0 && i < num_elem; i++) {
    ret = mbedtls_md5_update(&ctx, addr[i], len[i]);
  }
  if (ret == 0) {
    ret = mbedtls_md5_finish(&ctx, mac);
  }
  mbedtls_md5_free(&ctx);

  return (ret == 0) ? 0 : -1;
}

int sha1_vector(size_t num_elem, const u8 *addr[], const size_t *len, u8 *mac) {
  mbedtls_sha1_context ctx;
  int ret;

  mbedtls_sha1_init(&ctx);
  ret = mbedtls_sha1_starts(&ctx);
  for (size_t i = 0U; ret == 0 && i < num_elem; i++) {
    ret = mbedtls_sha1_update(&ctx, addr[i], len[i]);
  }
  if (ret == 0) {
    ret = mbedtls_sha1_finish(&ctx, mac);
  }
  mbedtls_sha1_free(&ctx);

  return (ret == 0) ? 0 : -1;
}

int sha256_vector(size_t num_elem, const u8 *addr[], const size_t *len, u8 *mac) {
  mbedtls_sha256_context ctx;
  int ret;

  mbedtls_sha256_init(&ctx);
  ret = mbedtls_sha256_starts(&ctx, 0);
  for (size_t i = 0U; ret == 0 && i < num_elem; i++) {
    ret = mbedtls_sha256_update(&ctx, addr[i], len[i]);
  }
  if (ret == 0) {
    ret = mbedtls_sha256_finish(&ctx, mac);
  }
  mbedtls_sha256_free(&ctx);

  return (ret == 0) ? 0 : -1;
}

static void *prv_aes_init(const u8 *key, size_t len, bool encrypt) {
  mbedtls_aes_context *ctx = os_malloc(sizeof(*ctx));
  int ret;

  if (ctx == NULL) {
    return NULL;
  }

  mbedtls_aes_init(ctx);
  ret = encrypt ? mbedtls_aes_setkey_enc(ctx, key, (unsigned int)len * 8U)
                : mbedtls_aes_setkey_dec(ctx, key, (unsigned int)len * 8U);
  if (ret != 0) {
    mbedtls_aes_free(ctx);
    os_free(ctx);
    return NULL;
  }

  return ctx;
}

static void prv_aes_deinit(void *ctx) {
  mbedtls_aes_free(ctx);
  os_free(ctx);
}

void *aes_encrypt_init(const u8 *key, size_t len) {
  return prv_aes_init(key, len, true);
}

int aes_encrypt(void *ctx, const u8 *plain, u8 *crypt) {
  return (mbedtls_aes_crypt_ecb(ctx, MBEDTLS_AES_ENCRYPT, plain, crypt) == 0) ? 0 : -1;
}

void aes_encrypt_deinit(void *ctx) {
  prv_aes_deinit(ctx);
}

void *aes_decrypt_init(const u8 *key, size_t len) {
  return prv_aes_init(key, len, false);
}

int aes_decrypt(void *ctx, const u8 *crypt, u8 *plain) {
  return (mbedtls_aes_crypt_ecb(ctx, MBEDTLS_AES_DECRYPT, crypt, plain) == 0) ? 0 : -1;
}

void aes_decrypt_deinit(void *ctx) {
  prv_aes_deinit(ctx);
}

int crypto_get_random(void *buf, size_t len) {
  return os_get_random(buf, len);
}
