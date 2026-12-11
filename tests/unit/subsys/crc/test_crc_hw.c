/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "crc_reference.h"

#include <pbl/crc/crc.h>
#include <pbl/drivers/crc.h>

#include <pbl_test.h>

static uint8_t s_data[1031];
static bool s_hw_available;
static unsigned int s_hw_calls;
static size_t s_hw_bytes;

const struct pbl_crc *const CRC = nullptr;

size_t pbl_crc_crc16_xmodem(const struct pbl_crc *crc, uint16_t *value, const void *data,
                            size_t len) {
  s_hw_calls++;
  if (!s_hw_available) {
    return 0;
  }
  const size_t done = len / 2;
  *value = ref_crc16_xmodem(*value, data, done);
  s_hw_bytes += done;
  return done;
}

size_t pbl_crc_crc32(const struct pbl_crc *crc, uint32_t *value, const void *data, size_t len) {
  s_hw_calls++;
  if (!s_hw_available) {
    return 0;
  }
  const size_t done = (len / 2) & ~(size_t)3;
  *value = ref_crc32(*value, data, done);
  s_hw_bytes += done;
  return done;
}

size_t pbl_crc_crc32_legacy(const struct pbl_crc *crc, uint32_t *reg, const void *data,
                            size_t len) {
  s_hw_calls++;
  if (!s_hw_available) {
    return 0;
  }
  const size_t done = (len / 2) & ~(size_t)3;
  *reg = ref_legacy_words(*reg, data, done);
  s_hw_bytes += done;
  return done;
}

PBL_TEST_SETUP(crc_hw) {
  uint32_t x = 0xcafef00d;
  for (size_t i = 0; i < sizeof(s_data); i++) {
    x = x * 1103515245U + 12345U;
    s_data[i] = (uint8_t)(x >> 16);
  }
  s_hw_available = true;
  s_hw_calls = 0;
  s_hw_bytes = 0;
}

PBL_TEST(crc_hw, crc16_xmodem_partial_offload) {
  const uint16_t expected = ref_crc16_xmodem(0, s_data, sizeof(s_data));

  pbl_test_assert_eq(pbl_crc16_xmodem(0, s_data, sizeof(s_data)), expected);
  pbl_test_assert_eq(s_hw_calls, 1);
  pbl_test_assert(s_hw_bytes > 0);

  const uint16_t head = pbl_crc16_xmodem(0, s_data, 100);
  pbl_test_assert_eq(pbl_crc16_xmodem(head, &s_data[100], sizeof(s_data) - 100), expected);
}

PBL_TEST(crc_hw, crc16_xmodem_short_stays_in_software) {
  pbl_test_assert_eq(pbl_crc16_xmodem(0, s_data, 15), ref_crc16_xmodem(0, s_data, 15));
  pbl_test_assert_eq(s_hw_calls, 0);
}

PBL_TEST(crc_hw, crc16_xmodem_unavailable_falls_back) {
  s_hw_available = false;
  pbl_test_assert_eq(pbl_crc16_xmodem(0, s_data, sizeof(s_data)),
                     ref_crc16_xmodem(0, s_data, sizeof(s_data)));
  pbl_test_assert_eq(s_hw_calls, 1);
}

PBL_TEST(crc_hw, crc32_partial_offload) {
  pbl_test_assert_eq(pbl_crc32(0, s_data, sizeof(s_data)), ref_crc32(0, s_data, sizeof(s_data)));
  pbl_test_assert_eq(s_hw_calls, 1);
  pbl_test_assert(s_hw_bytes > 0);

  const uint32_t head = pbl_crc32(0, s_data, 100);
  pbl_test_assert_eq(pbl_crc32(head, &s_data[100], sizeof(s_data) - 100),
                     ref_crc32(0, s_data, sizeof(s_data)));
}

PBL_TEST(crc_hw, crc32_short_stays_in_software) {
  pbl_test_assert_eq(pbl_crc32(0, s_data, 15), ref_crc32(0, s_data, 15));
  pbl_test_assert_eq(s_hw_calls, 0);
}

PBL_TEST(crc_hw, crc32_unavailable_falls_back) {
  s_hw_available = false;
  pbl_test_assert_eq(pbl_crc32(0, s_data, sizeof(s_data)), ref_crc32(0, s_data, sizeof(s_data)));
  pbl_test_assert_eq(s_hw_calls, 1);
}

PBL_TEST(crc_hw, legacy_partial_offload) {
  for (size_t first = 0; first < 8; first++) {
    struct pbl_crc32_legacy ctx;
    pbl_crc32_legacy_init(&ctx);
    pbl_crc32_legacy_update(&ctx, s_data, first);
    pbl_crc32_legacy_update(&ctx, &s_data[first], sizeof(s_data) - first);
    pbl_test_assert_eq(pbl_crc32_legacy_finish(&ctx), ref_legacy(s_data, sizeof(s_data)));
  }
  pbl_test_assert(s_hw_bytes > 0);
}

PBL_TEST(crc_hw, legacy_unavailable_falls_back) {
  s_hw_available = false;
  pbl_test_assert_eq(pbl_crc32_legacy(s_data, sizeof(s_data)), ref_legacy(s_data, sizeof(s_data)));
  pbl_test_assert(s_hw_calls > 0);
}
