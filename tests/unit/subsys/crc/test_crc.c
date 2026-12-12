/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "crc_reference.h"

#include <string.h>

#include <pbl/crc/crc.h>

#include <pbl_test.h>

static const char s_check[] = "123456789";
static uint8_t s_data[1031];

PBL_TEST_SETUP(crc) {
  uint32_t x = 0x12345678;
  for (size_t i = 0; i < sizeof(s_data); i++) {
    x = x * 1103515245U + 12345U;
    s_data[i] = (uint8_t)(x >> 16);
  }
}

PBL_TEST(crc, crc8_check) {
  pbl_test_assert_eq(pbl_crc8(0, s_check, strlen(s_check)), 0x3e);
  pbl_test_assert_eq(pbl_crc8_reversed(0, s_check, strlen(s_check)), 0x9b);
  pbl_test_assert_eq(pbl_crc8(0, s_check, 0), 0);
}

PBL_TEST(crc, crc8_streaming) {
  const uint8_t whole = pbl_crc8(0, s_data, sizeof(s_data));
  for (size_t split = 0; split <= 16; split++) {
    pbl_test_assert_eq(pbl_crc8(pbl_crc8(0, s_data, split), &s_data[split], sizeof(s_data) - split),
                       whole);
  }
}

PBL_TEST(crc, crc8_reversed_is_crc8_of_reversed_bytes) {
  uint8_t reversed[64];
  for (size_t i = 0; i < sizeof(reversed); i++) {
    reversed[i] = s_data[sizeof(reversed) - 1 - i];
  }
  pbl_test_assert_eq(pbl_crc8_reversed(0, s_data, sizeof(reversed)),
                     pbl_crc8(0, reversed, sizeof(reversed)));
}

PBL_TEST(crc, crc16_xmodem_check) {
  pbl_test_assert_eq(pbl_crc16_xmodem(0, s_check, strlen(s_check)), 0x31c3);
  pbl_test_assert_eq(pbl_crc16_xmodem(0x1234, nullptr, 0), 0x1234);
  pbl_test_assert_eq(pbl_crc16_xmodem(0, s_check, 0), 0);
  pbl_test_assert_eq(pbl_crc16_xmodem(0, s_data, sizeof(s_data)),
                     ref_crc16_xmodem(0, s_data, sizeof(s_data)));
}

PBL_TEST(crc, crc16_xmodem_streaming) {
  const uint16_t whole = pbl_crc16_xmodem(0, s_data, sizeof(s_data));
  for (size_t split = 0; split < sizeof(s_data); split += 97) {
    const uint16_t head = pbl_crc16_xmodem(0, s_data, split);
    pbl_test_assert_eq(pbl_crc16_xmodem(head, &s_data[split], sizeof(s_data) - split), whole);
  }
}

PBL_TEST(crc, crc32_check) {
  pbl_test_assert_eq(pbl_crc32(0, s_check, strlen(s_check)), 0xcbf43926);
  pbl_test_assert_eq(pbl_crc32(0, nullptr, 0), 0);
  pbl_test_assert_eq(pbl_crc32(0, s_check, 0), 0);
  pbl_test_assert_eq(pbl_crc32(0, s_data, sizeof(s_data)), ref_crc32(0, s_data, sizeof(s_data)));
}

PBL_TEST(crc, crc32_streaming) {
  const uint32_t whole = pbl_crc32(0, s_data, sizeof(s_data));
  for (size_t split = 0; split < sizeof(s_data); split += 97) {
    const uint32_t head = pbl_crc32(0, s_data, split);
    pbl_test_assert_eq(pbl_crc32(head, &s_data[split], sizeof(s_data) - split), whole);
  }
}

PBL_TEST(crc, crc32_residue) {
  uint8_t msg[32];
  memcpy(msg, s_data, 28);
  const uint32_t crc = pbl_crc32(0, msg, 28);
  memcpy(&msg[28], &crc, sizeof(crc));
  pbl_test_assert_eq(pbl_crc32(0, msg, sizeof(msg)), PBL_CRC32_RESIDUE);
}

PBL_TEST(crc, legacy_vectors) {
  pbl_test_assert_eq(pbl_crc32_legacy(s_check, strlen(s_check)), 0xaff19057);
  pbl_test_assert_eq(pbl_crc32_legacy("1234", 4), 0xc2091428);
  pbl_test_assert_eq(pbl_crc32_legacy(s_check, 0), 0xffffffff);
  for (size_t len = 0; len < 64; len++) {
    pbl_test_assert_eq(pbl_crc32_legacy(s_data, len), ref_legacy(s_data, len));
  }
}

PBL_TEST(crc, legacy_streaming) {
  const uint32_t whole = pbl_crc32_legacy(s_data, sizeof(s_data));
  for (size_t first = 0; first < 9; first++) {
    for (size_t second = 0; second < 9; second++) {
      struct pbl_crc32_legacy ctx;
      pbl_crc32_legacy_init(&ctx);
      pbl_crc32_legacy_update(&ctx, s_data, first);
      pbl_crc32_legacy_update(&ctx, &s_data[first], second);
      pbl_crc32_legacy_update(&ctx, &s_data[first + second], sizeof(s_data) - first - second);
      pbl_test_assert_eq(pbl_crc32_legacy_finish(&ctx), whole);
    }
  }
}
