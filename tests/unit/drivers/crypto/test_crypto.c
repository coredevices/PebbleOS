/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/crypto/driver.h>

#include <pbl_test.h>

static int s_init_ret;
static int s_calls;
static bool s_encrypt;
static const uint8_t *s_key;
static size_t s_key_len;
static uint8_t *s_out;
static const uint8_t *s_in;
static size_t s_nblocks;

static int prv_init(const struct pbl_crypto *crypto) {
  return s_init_ret;
}

static size_t prv_sha256_blocks(const struct pbl_crypto *crypto, uint32_t state[8],
                                const void *data, size_t nblocks) {
  s_calls++;
  state[0] = 0x5a5a5a5a;
  s_in = data;
  s_nblocks = nblocks;
  return nblocks - 1U;
}

static size_t prv_aes_ecb(const struct pbl_crypto *crypto, bool encrypt, const uint8_t *key,
                          size_t key_len, uint8_t *out, const uint8_t *in, size_t nblocks) {
  s_calls++;
  s_encrypt = encrypt;
  s_key = key;
  s_key_len = key_len;
  s_out = out;
  s_in = in;
  s_nblocks = nblocks;
  return nblocks;
}

static const struct pbl_crypto_ops s_ops = {
  .init = prv_init,
  .sha256_blocks = prv_sha256_blocks,
  .aes_ecb = prv_aes_ecb,
};

static const struct pbl_crypto_ops s_none_ops = {0};

PBL_CRYPTO_STATE_DEFINE(s_crypto);
static const struct pbl_crypto s_crypto = PBL_CRYPTO_INIT(s_crypto, "crypto", nullptr, &s_ops);

PBL_CRYPTO_STATE_DEFINE(s_none);
static const struct pbl_crypto s_none = PBL_CRYPTO_INIT(s_none, "none", nullptr, &s_none_ops);

static const uint8_t s_key_buf[16];
static const uint8_t s_in_buf[64];
static uint8_t s_out_buf[64];

PBL_TEST_SETUP(crypto) {
  s_crypto_device_state = (struct pbl_device_state){0};
  s_none_device_state = (struct pbl_device_state){0};
  s_init_ret = 0;
  s_calls = 0;
  s_encrypt = false;
  s_key = nullptr;
  s_key_len = 0;
  s_out = nullptr;
  s_in = nullptr;
  s_nblocks = 0;
}

PBL_TEST(crypto, sha256) {
  uint32_t state[8] = {0};

  pbl_test_assert_eq(pbl_device_init(&s_crypto.dev), 0);
  pbl_test_assert_eq(pbl_crypto_sha256_blocks(&s_crypto, state, s_in_buf, 1), 0);
  pbl_test_assert_eq(state[0], 0x5a5a5a5a);
  pbl_test_assert_ptr_eq(s_in, s_in_buf);
  pbl_test_assert_eq(s_nblocks, 1);
}

PBL_TEST(crypto, aes_ecb_direction) {
  pbl_test_assert_eq(pbl_device_init(&s_crypto.dev), 0);

  pbl_test_assert_eq(pbl_crypto_aes_ecb_encrypt(&s_crypto, s_key_buf, 16, s_out_buf, s_in_buf, 4),
                     4);
  pbl_test_assert(s_encrypt);
  pbl_test_assert_ptr_eq(s_key, s_key_buf);
  pbl_test_assert_eq(s_key_len, 16);
  pbl_test_assert_ptr_eq(s_out, s_out_buf);
  pbl_test_assert_ptr_eq(s_in, s_in_buf);
  pbl_test_assert_eq(s_nblocks, 4);

  pbl_test_assert_eq(pbl_crypto_aes_ecb_decrypt(&s_crypto, s_key_buf, 16, s_out_buf, s_in_buf, 2),
                     2);
  pbl_test_assert(!s_encrypt);
  pbl_test_assert_eq(s_nblocks, 2);
}

PBL_TEST(crypto, nothing_done_when_not_ready) {
  uint32_t state[8] = {0};

  pbl_test_assert_eq(pbl_crypto_sha256_blocks(&s_crypto, state, s_in_buf, 1), 0);
  pbl_test_assert_eq(pbl_crypto_aes_ecb_encrypt(&s_crypto, s_key_buf, 16, s_out_buf, s_in_buf, 4),
                     0);

  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_crypto.dev), -EIO);
  pbl_test_assert_eq(pbl_crypto_aes_ecb_decrypt(&s_crypto, s_key_buf, 16, s_out_buf, s_in_buf, 4),
                     0);
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(crypto, missing_algorithms) {
  uint32_t state[8] = {0};

  pbl_test_assert_eq(pbl_device_init(&s_none.dev), 0);
  pbl_test_assert_eq(pbl_crypto_sha256_blocks(&s_none, state, s_in_buf, 1), 0);
  pbl_test_assert_eq(pbl_crypto_aes_ecb_encrypt(&s_none, s_key_buf, 16, s_out_buf, s_in_buf, 4), 0);
  pbl_test_assert_eq(pbl_crypto_aes_ecb_decrypt(&s_none, s_key_buf, 16, s_out_buf, s_in_buf, 4), 0);
  pbl_test_assert_eq(state[0], 0);
}
