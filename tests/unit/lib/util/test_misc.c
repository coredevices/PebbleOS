/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/misc.h>

#include <pbl_test.h>

struct pair {
  int16_t a;
  int16_t b;
};

PBL_TEST(misc, swap) {
  int16_t x = -1;
  int16_t y = 7;
  PBL_SWAP(x, y);
  pbl_test_assert_eq(x, 7);
  pbl_test_assert_eq(y, -1);

  struct pair p = {.a = 1, .b = 2};
  PBL_SWAP(p.a, p.b);
  pbl_test_assert_eq(p.a, 2);
  pbl_test_assert_eq(p.b, 1);
}

PBL_TEST(misc, fourcc) {
  pbl_test_assert_eq(PBL_FOURCC('P', 'D', 'C', 'S'), 0x50444353);
  pbl_test_assert_eq(PBL_FOURCC('\x89', 'P', 'N', 'G'), 0x89504e47);
}

PBL_TEST(misc, container_of) {
  struct pair p;
  pbl_test_assert(PBL_CONTAINER_OF(&p.b, struct pair, b) == &p);
}
