/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/util/bits.h>

#include <pbl_test.h>

static_assert(PBL_GENMASK(7, 4) == 0xF0U, "");
static_assert(PBL_FIELD_PREP(PBL_GENMASK(7, 4), 0x4U) == 0x40U, "");

#if PBL_GENMASK(3, 0) != 0x0FU
#error "PBL_GENMASK not usable in #if"
#endif

PBL_TEST(bits, bit) {
  pbl_test_assert_eq(PBL_BIT(0), 0x1);
  pbl_test_assert_eq(PBL_BIT(7), 0x80);
  pbl_test_assert(PBL_BIT(31) == 0x80000000U);
  pbl_test_assert(PBL_BIT64(63) == 0x8000000000000000ULL);
  pbl_test_assert(sizeof(PBL_BIT(0)) == sizeof(uint32_t));
  pbl_test_assert(sizeof(PBL_BIT64(0)) == sizeof(uint64_t));
}

PBL_TEST(bits, bit_mask) {
  pbl_test_assert_eq(PBL_BIT_MASK(0), 0x0);
  pbl_test_assert_eq(PBL_BIT_MASK(1), 0x1);
  pbl_test_assert_eq(PBL_BIT_MASK(12), 0xFFF);
  pbl_test_assert(PBL_BIT_MASK(31) == 0x7FFFFFFFU);
  pbl_test_assert(PBL_BIT64_MASK(40) == 0xFFFFFFFFFFULL);
}

PBL_TEST(bits, genmask) {
  pbl_test_assert_eq(PBL_GENMASK(0, 0), 0x1);
  pbl_test_assert_eq(PBL_GENMASK(7, 0), 0xFF);
  pbl_test_assert_eq(PBL_GENMASK(6, 5), 0x60);
  pbl_test_assert(PBL_GENMASK(31, 0) == 0xFFFFFFFFU);
  pbl_test_assert(PBL_GENMASK(31, 31) == 0x80000000U);
  pbl_test_assert(sizeof(PBL_GENMASK(31, 0)) == sizeof(uint32_t));
  pbl_test_assert(PBL_GENMASK64(63, 0) == 0xFFFFFFFFFFFFFFFFULL);
  pbl_test_assert(PBL_GENMASK64(39, 32) == 0xFF00000000ULL);
}

PBL_TEST(bits, lsb_get) {
  pbl_test_assert_eq(PBL_LSB_GET(0U), 0);
  pbl_test_assert_eq(PBL_LSB_GET(0x0CU), 0x04);
  pbl_test_assert(PBL_LSB_GET(0x80000000U) == 0x80000000U);
}

PBL_TEST(bits, field_get) {
  uint8_t reg = 0xB6;

  pbl_test_assert_eq(PBL_FIELD_GET(PBL_GENMASK(7, 4), reg), 0xB);
  pbl_test_assert_eq(PBL_FIELD_GET(PBL_GENMASK(3, 2), reg), 0x1);
  pbl_test_assert_eq(PBL_FIELD_GET(PBL_BIT(0), reg), 0);
  pbl_test_assert_eq(PBL_FIELD_GET(PBL_BIT(1), reg), 1);
  pbl_test_assert(PBL_FIELD_GET(PBL_GENMASK(31, 28), 0xA0000000U) == 0xAU);
  pbl_test_assert(PBL_FIELD_GET(PBL_GENMASK64(47, 40), 0x123456789ABCULL) == 0x12ULL);
}

PBL_TEST(bits, field_prep) {
  pbl_test_assert_eq(PBL_FIELD_PREP(PBL_GENMASK(7, 4), 0x9), 0x90);
  pbl_test_assert_eq(PBL_FIELD_PREP(PBL_GENMASK(6, 5), 0x7), 0x60);
  pbl_test_assert_eq(PBL_FIELD_PREP(PBL_GENMASK(4, 0), 0), 0);
  pbl_test_assert(PBL_FIELD_PREP(PBL_GENMASK(31, 30), 0x3U) == 0xC0000000U);
  pbl_test_assert(PBL_FIELD_PREP(PBL_GENMASK64(47, 40), 0x12ULL) == 0x120000000000ULL);

  for (unsigned int v = 0; v < 16; v++) {
    pbl_test_assert_eq(PBL_FIELD_GET(PBL_GENMASK(5, 2), PBL_FIELD_PREP(PBL_GENMASK(5, 2), v)), v);
  }
}

PBL_TEST(bits, write_bit) {
  uint32_t var = 0x10;

  PBL_WRITE_BIT(var, 0, true);
  pbl_test_assert_eq(var, 0x11);
  PBL_WRITE_BIT(var, 4, false);
  pbl_test_assert_eq(var, 0x01);
  PBL_WRITE_BIT(var, 31, 1);
  pbl_test_assert(var == 0x80000001U);
  PBL_WRITE_BIT(var, 31, 0);
  pbl_test_assert_eq(var, 0x01);

  uint64_t var64 = 0x100000001ULL;

  PBL_WRITE_BIT(var64, 0, false);
  pbl_test_assert(var64 == 0x100000000ULL);
  PBL_WRITE_BIT(var64, 63, true);
  pbl_test_assert(var64 == 0x8000000100000000ULL);
  PBL_WRITE_BIT(var64, 32, false);
  pbl_test_assert(var64 == 0x8000000000000000ULL);

  uint8_t var8 = 0xFF;

  PBL_WRITE_BIT(var8, 3, false);
  pbl_test_assert_eq(var8, 0xF7);
  PBL_WRITE_BIT(var8, 3, true);
  pbl_test_assert_eq(var8, 0xFF);
}
