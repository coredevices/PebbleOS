/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/bitops.h>

#include <pbl_test.h>

PBL_TEST(bitops, bitset8) {
  uint8_t set[3] = {};

  pbl_bitset8_set(set, 0);
  pbl_bitset8_set(set, 9);
  pbl_bitset8_set(set, 23);
  pbl_test_assert_eq(set[0], 0x01);
  pbl_test_assert_eq(set[1], 0x02);
  pbl_test_assert_eq(set[2], 0x80);
  pbl_test_assert(pbl_bitset8_get(set, 9));
  pbl_test_assert(!pbl_bitset8_get(set, 10));

  pbl_bitset8_clear(set, 9);
  pbl_test_assert_eq(set[1], 0x00);

  pbl_bitset8_update(set, 12, true);
  pbl_test_assert(pbl_bitset8_get(set, 12));
  pbl_bitset8_update(set, 12, false);
  pbl_test_assert(!pbl_bitset8_get(set, 12));
  pbl_test_assert_eq(set[0], 0x01);
  pbl_test_assert_eq(set[2], 0x80);
}

PBL_TEST(bitops, bitset32) {
  uint32_t set[2] = {};

  pbl_bitset32_set(set, 31);
  pbl_bitset32_set(set, 32);
  pbl_test_assert_eq(set[0], 0x80000000);
  pbl_test_assert_eq(set[1], 0x00000001);
  pbl_test_assert(pbl_bitset32_get(set, 31));
  pbl_test_assert(pbl_bitset32_get(set, 32));
  pbl_test_assert(!pbl_bitset32_get(set, 0));

  pbl_bitset32_clear(set, 31);
  pbl_test_assert_eq(set[0], 0);

  pbl_bitset32_update(set, 5, true);
  pbl_test_assert_eq(set[0], 0x20);
  pbl_bitset32_update(set, 5, false);
  pbl_test_assert_eq(set[0], 0);
}

PBL_TEST(bitops, rotl32) {
  pbl_test_assert_eq(pbl_rotl32(0x80000001, 0), 0x80000001);
  pbl_test_assert_eq(pbl_rotl32(0x80000001, 1), 0x00000003);
  pbl_test_assert_eq(pbl_rotl32(0x12345678, 8), 0x34567812);
  pbl_test_assert_eq(pbl_rotl32(0x12345678, 32), 0x12345678);
  pbl_test_assert_eq(pbl_rotl32(0x12345678, 40), 0x34567812);
  pbl_test_assert_eq(pbl_rotl32(0x12345678, (unsigned int)-8), 0x78123456);
}

PBL_TEST(bitops, bitrev8) {
  pbl_test_assert_eq(pbl_bitrev8(0x00), 0x00);
  pbl_test_assert_eq(pbl_bitrev8(0x01), 0x80);
  pbl_test_assert_eq(pbl_bitrev8(0x0f), 0xf0);
  pbl_test_assert_eq(pbl_bitrev8(0xa5), 0xa5);
  pbl_test_assert_eq(pbl_bitrev8(0x12), 0x48);
  for (unsigned int v = 0; v < 256; v++) {
    pbl_test_assert_eq(pbl_bitrev8(pbl_bitrev8((uint8_t)v)), v);
  }
}

PBL_TEST(bitops, bitrev32) {
  pbl_test_assert_eq(pbl_bitrev32(0x00000000U), 0x00000000U);
  pbl_test_assert_eq(pbl_bitrev32(0x00000001U), 0x80000000U);
  pbl_test_assert_eq(pbl_bitrev32(0x80000000U), 0x00000001U);
  pbl_test_assert_eq(pbl_bitrev32(0x12345678U), 0x1E6A2C48U);
  pbl_test_assert_eq(pbl_bitrev32(0xFFFFFFFFU), 0xFFFFFFFFU);
}
