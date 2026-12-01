/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "random.h"

#include <pbl/drivers/rng.h>
#include <pbl/util/byteorder.h>

#define SIPHASH_KEY_LEN 16U

static uint8_t s_key[SIPHASH_KEY_LEN];

static inline uint64_t prv_rotl(uint64_t x, unsigned int b) {
  return (x << b) | (x >> (64U - b));
}

#define SIPROUND(v0, v1, v2, v3) \
  do {                           \
    v0 += v1;                    \
    v1 = prv_rotl(v1, 13);       \
    v1 ^= v0;                    \
    v0 = prv_rotl(v0, 32);       \
    v2 += v3;                    \
    v3 = prv_rotl(v3, 16);       \
    v3 ^= v2;                    \
    v0 += v3;                    \
    v3 = prv_rotl(v3, 21);       \
    v3 ^= v0;                    \
    v2 += v1;                    \
    v1 = prv_rotl(v1, 17);       \
    v1 ^= v2;                    \
    v2 = prv_rotl(v2, 32);       \
  } while (0)

uint64_t pbl_net__siphash(const uint8_t key[16], const void *data, size_t len) {
  const uint8_t *p = data;
  const uint64_t k0 = pbl_get_le64(key);
  const uint64_t k1 = pbl_get_le64(&key[8]);
  uint64_t v0 = 0x736f6d6570736575ULL ^ k0;
  uint64_t v1 = 0x646f72616e646f6dULL ^ k1;
  uint64_t v2 = 0x6c7967656e657261ULL ^ k0;
  uint64_t v3 = 0x7465646279746573ULL ^ k1;
  uint64_t b = (uint64_t)len << 56;
  size_t i;

  for (i = 0U; i + 8U <= len; i += 8U) {
    uint64_t m = pbl_get_le64(&p[i]);

    v3 ^= m;
    SIPROUND(v0, v1, v2, v3);
    SIPROUND(v0, v1, v2, v3);
    v0 ^= m;
  }

  for (size_t j = 0U; i + j < len; j++) {
    b |= (uint64_t)p[i + j] << (8U * j);
  }

  v3 ^= b;
  SIPROUND(v0, v1, v2, v3);
  SIPROUND(v0, v1, v2, v3);
  v0 ^= b;

  v2 ^= 0xFFU;
  SIPROUND(v0, v1, v2, v3);
  SIPROUND(v0, v1, v2, v3);
  SIPROUND(v0, v1, v2, v3);
  SIPROUND(v0, v1, v2, v3);

  return v0 ^ v1 ^ v2 ^ v3;
}

int pbl_net__random_init(void) {
  return pbl_rng_read(RNG, s_key, sizeof(s_key));
}

int pbl_net__random_u32(uint32_t *v) {
  return pbl_rng_read(RNG, v, sizeof(*v));
}

uint64_t pbl_net__keyed_hash(const void *data, size_t len) {
  return pbl_net__siphash(s_key, data, len);
}
