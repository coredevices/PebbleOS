/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl/crc/crc.h>

#include <pbl_test.h>

static struct pbl_crc32_legacy cksum;

PBL_TEST_SETUP(crc32_legacy) {
  memset(&cksum, 0xcc, sizeof cksum);
  pbl_crc32_legacy_init(&cksum);
}

static void update(const void *restrict data, size_t length) {
  pbl_crc32_legacy_update(&cksum, data, length);
}

#define assert_checksum(EXPECTED)                                                            \
  do {                                                                                       \
    uint32_t checksum = pbl_crc32_legacy_finish(&cksum);                                     \
    uint32_t expected = (EXPECTED);                                                          \
    if (checksum != expected) {                                                              \
      char error_msg[256];                                                                   \
      snprintf(error_msg, sizeof(error_msg), "%#08" PRIx32 " != %#08" PRIx32 "\n", expected, \
               checksum);                                                                    \
      pbl_test_fail("expected != checksum: %s", error_msg);                                  \
    }                                                                                        \
  } while (0)

PBL_TEST(crc32_legacy, no_data) {
  assert_checksum(0xffffffff);
}

PBL_TEST(crc32_legacy, one_byte) {
  update("A", 1);
  assert_checksum(0xf743b0bb);
}

PBL_TEST(crc32_legacy, standard) {
  update("123456789", 9);
  assert_checksum(0xaff19057);
}

PBL_TEST(crc32_legacy, one_word) {
  update("1234", 4);
  assert_checksum(0xc2091428);
}

PBL_TEST(crc32_legacy, repeated_byte) {
  update("1111", 4);
  assert_checksum(0x13cbc447);
}

PBL_TEST(crc32_legacy, two_words) {
  update("abcd", 4);
  update("efgh", 4);
  assert_checksum(0x18c4859c);
}

PBL_TEST(crc32_legacy, split_word) {
  update("123", 3);
  update("4", 1);
  assert_checksum(0xc2091428);
}

PBL_TEST(crc32_legacy, finish_with_partial) {
  update("1234", 4);
  update("5", 1);
  assert_checksum(0xec5baa37);
}

PBL_TEST(crc32_legacy, start_with_partial) {
  update("123", 3);
  update("4567", 4);
  update("8", 1);
  assert_checksum(0xfefc54f9);
}

PBL_TEST(crc32_legacy, start_and_finish_with_partial) {
  update("12", 2);
  update("3456", 4);
  update("78", 2);
  assert_checksum(0xfefc54f9);
}

PBL_TEST(crc32_legacy, long_input) {
  update("1234567890abcdefghijklmnopqrstuvwxyz", 36);
  assert_checksum(0x586c447d);
}

PBL_TEST(crc32_legacy, convenience_wrapper) {
  uint32_t sum = pbl_crc32_legacy("12345", 5);
  pbl_test_assert_eq(sum, 0xec5baa37);
}
