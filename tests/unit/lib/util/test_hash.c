/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/hash.h>

#include <pbl_test.h>

PBL_TEST(hash, empty) {
  pbl_test_assert_eq(hash((const uint8_t *)"", 0), HASH_INIT);
}

PBL_TEST(hash, known_value) {
  // 5381 * 33 + 'a'
  pbl_test_assert_eq(hash((const uint8_t *)"a", 1), 177670);
}

PBL_TEST(hash, chunks_match_whole) {
  const char *s = "the quick brown fox";
  const size_t len = strlen(s);
  uint32_t h = hash_update(HASH_INIT, s, 4);

  h = hash_update(h, s + 4, len - 4);
  pbl_test_assert_eq(h, hash((const uint8_t *)s, len));
}
