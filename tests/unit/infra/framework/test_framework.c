/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/fatal.h>

#include <pbl_test.h>

static int s_setups;
static int s_teardowns;
static int s_runs;

PBL_TEST_SETUP(framework) {
  pbl_test_assert_eq(s_setups, s_teardowns);
  s_setups++;
}

PBL_TEST_TEARDOWN(framework) {
  s_teardowns++;
  pbl_test_assert_eq(s_setups, s_teardowns);
}

// Runs first, in name order.
PBL_TEST(framework, a_setup_runs_first) {
  pbl_test_assert_eq(s_setups, 1);
  pbl_test_assert_eq(s_teardowns, 0);
  pbl_test_assert_eq(s_runs++, 0);
}

PBL_TEST(framework, b_teardown_runs_after) {
  pbl_test_assert_eq(s_setups, 2);
  pbl_test_assert_eq(s_teardowns, 1);
  pbl_test_assert_eq(s_runs++, 1);
}

PBL_TEST(framework, int_compare_by_value) {
  pbl_test_assert_eq((uint8_t)255, 255);
  pbl_test_assert_eq(UINT64_MAX, UINT64_MAX);
  pbl_test_assert_eq(INT64_MIN, INT64_MIN);
  pbl_test_assert_ne(UINT32_MAX, -1);
  pbl_test_assert_lt(-1, 0U);
  pbl_test_assert_gt(UINT64_MAX, INT64_MAX);
  pbl_test_assert_le(INT64_MIN, (uint8_t)0);
  pbl_test_assert_ge(0U, -1);
  pbl_test_assert_within(-1, -2, 0U);
  pbl_test_assert_near(10, 12, 2);
}

PBL_TEST(framework, ptr_str_mem) {
  static const char buf[] = "abc";

  pbl_test_assert_ptr_eq(buf, &buf[0]);
  pbl_test_assert_ptr_eq(nullptr, nullptr);
  pbl_test_assert_str_eq("abc", buf);
  pbl_test_assert_str_eq(nullptr, nullptr);
  pbl_test_assert_mem_eq("abc", buf, sizeof(buf));
  pbl_test_assert_mem_eq(nullptr, nullptr, 0);
}

PBL_TEST(framework, ok) {
  pbl_test_assert_ok(0);
  pbl_test_assert_ok(1);
}

PBL_TEST(framework, panic) {
  int after = 0;

  pbl_test_assert_panic(pbl_panic("expected"));
  after = 1;
  pbl_test_assert_eq(after, 1);
}
