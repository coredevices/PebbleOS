/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/byteorder.h>

#include <pbl_test.h>

PBL_TEST(byteorder, be16) {
  const uint8_t wire[] = {0x12, 0x34};
  uint16_t raw;
  memcpy(&raw, wire, sizeof(raw));

  pbl_test_assert_eq(pbl_be16_to_cpu(raw), 0x1234);
  pbl_test_assert_eq(pbl_cpu_to_be16(0x1234), raw);
  pbl_test_assert_eq(pbl_be16_to_cpu(pbl_cpu_to_be16(0xbeef)), 0xbeef);
}

PBL_TEST(byteorder, be32) {
  const uint8_t wire[] = {0x12, 0x34, 0x56, 0x78};
  uint32_t raw;
  memcpy(&raw, wire, sizeof(raw));

  pbl_test_assert_eq(pbl_be32_to_cpu(raw), 0x12345678);
  pbl_test_assert_eq(pbl_cpu_to_be32(0x12345678), raw);
  pbl_test_assert_eq(pbl_be32_to_cpu(pbl_cpu_to_be32(0xdeadbeef)), 0xdeadbeef);
}

PBL_TEST(byteorder, le) {
  const uint8_t wire[] = {0x78, 0x56, 0x34, 0x12};
  uint16_t raw16;
  uint32_t raw32;
  memcpy(&raw16, wire, sizeof(raw16));
  memcpy(&raw32, wire, sizeof(raw32));

  pbl_test_assert_eq(pbl_le16_to_cpu(raw16), 0x5678);
  pbl_test_assert_eq(pbl_le32_to_cpu(raw32), 0x12345678);
  pbl_test_assert_eq(pbl_cpu_to_le16(0x5678), raw16);
  pbl_test_assert_eq(pbl_cpu_to_le32(0x12345678), raw32);
}

PBL_TEST(byteorder, be16_wrapper) {
  const pbl_be16_t be = pbl_be16_make(0xabcd);
  const uint8_t *bytes = (const uint8_t *)&be;

  pbl_test_assert_eq(bytes[0], 0xab);
  pbl_test_assert_eq(bytes[1], 0xcd);
  pbl_test_assert_eq(pbl_be16_get(be), 0xabcd);
}

PBL_TEST(byteorder, be64) {
  const uint8_t wire[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef};
  uint64_t raw;
  memcpy(&raw, wire, sizeof(raw));

  pbl_test_assert(pbl_be64_to_cpu(raw) == 0x0123456789abcdefULL);
  pbl_test_assert(pbl_cpu_to_be64(0x0123456789abcdefULL) == raw);
  pbl_test_assert(pbl_le64_to_cpu(raw) == 0xefcdab8967452301ULL);
  pbl_test_assert(pbl_cpu_to_le64(0xefcdab8967452301ULL) == raw);
}

PBL_TEST(byteorder, get_unaligned) {
  const uint8_t buf[] = {0xff, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
  const uint8_t *p = &buf[1];

  pbl_test_assert_eq(pbl_get_le16(p), 0x0201);
  pbl_test_assert_eq(pbl_get_be16(p), 0x0102);
  pbl_test_assert_eq(pbl_get_le24(p), 0x030201);
  pbl_test_assert_eq(pbl_get_be24(p), 0x010203);
  pbl_test_assert_eq(pbl_get_le32(p), 0x04030201);
  pbl_test_assert_eq(pbl_get_be32(p), 0x01020304);
  pbl_test_assert(pbl_get_le64(p) == 0x0807060504030201ULL);
  pbl_test_assert(pbl_get_be64(p) == 0x0102030405060708ULL);
}

PBL_TEST(byteorder, put_unaligned) {
  const uint8_t le[] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
  const uint8_t be[] = {0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01};
  uint8_t buf[10];

  memset(buf, 0xaa, sizeof(buf));
  pbl_put_le16(0x0201, &buf[1]);
  pbl_test_assert_eq(memcmp(&buf[1], le, 2), 0);
  pbl_put_be16(0x0201, &buf[1]);
  pbl_test_assert_eq(memcmp(&buf[1], &be[6], 2), 0);

  pbl_put_le24(0x030201, &buf[1]);
  pbl_test_assert_eq(memcmp(&buf[1], le, 3), 0);
  pbl_put_be24(0x030201, &buf[1]);
  pbl_test_assert_eq(memcmp(&buf[1], &be[5], 3), 0);

  pbl_put_le32(0x04030201, &buf[1]);
  pbl_test_assert_eq(memcmp(&buf[1], le, 4), 0);
  pbl_put_be32(0x04030201, &buf[1]);
  pbl_test_assert_eq(memcmp(&buf[1], &be[4], 4), 0);

  pbl_put_le64(0x0807060504030201ULL, &buf[1]);
  pbl_test_assert_eq(memcmp(&buf[1], le, 8), 0);
  pbl_put_be64(0x0807060504030201ULL, &buf[1]);
  pbl_test_assert_eq(memcmp(&buf[1], be, 8), 0);

  pbl_test_assert_eq(buf[0], 0xaa);
  pbl_test_assert_eq(buf[9], 0xaa);
}

static const struct PBL_PACKED {
  uint16_t le16;
  uint32_t le32;
  uint64_t le64;
  uint16_t be16;
  uint32_t be32;
  uint64_t be64;
} s_fields = {
  .le16 = PBL_CPU_TO_LE16(0x0201),
  .le32 = PBL_CPU_TO_LE32(0x04030201),
  .le64 = PBL_CPU_TO_LE64(0x0807060504030201ULL),
  .be16 = PBL_CPU_TO_BE16(0x0102),
  .be32 = PBL_CPU_TO_BE32(0x01020304),
  .be64 = PBL_CPU_TO_BE64(0x0102030405060708ULL),
};

PBL_TEST(byteorder, static_initializer) {
  const uint8_t expected[] = {
    0x01, 0x02, 0x01, 0x02, 0x03, 0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
    0x01, 0x02, 0x01, 0x02, 0x03, 0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
  };

  pbl_test_assert_eq(sizeof(s_fields), sizeof(expected));
  pbl_test_assert_mem_eq(&s_fields, expected, sizeof(expected));
}

PBL_TEST(byteorder, macros) {
  pbl_test_assert_eq(PBL_CPU_TO_LE16(0x1234), pbl_cpu_to_le16(0x1234));
  pbl_test_assert_eq(PBL_CPU_TO_LE32(0x12345678), pbl_cpu_to_le32(0x12345678));
  pbl_test_assert(PBL_CPU_TO_LE64(0x0123456789abcdefULL) == pbl_cpu_to_le64(0x0123456789abcdefULL));
  pbl_test_assert_eq(PBL_CPU_TO_BE16(0x1234), pbl_cpu_to_be16(0x1234));
  pbl_test_assert_eq(PBL_CPU_TO_BE32(0x12345678), pbl_cpu_to_be32(0x12345678));
  pbl_test_assert(PBL_CPU_TO_BE64(0x0123456789abcdefULL) == pbl_cpu_to_be64(0x0123456789abcdefULL));
}
