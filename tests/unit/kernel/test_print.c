/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/print.h>

#include <pbl_test.h>

static char s_out[256];
static size_t s_len;
static int s_calls;

static void prv_output(const char *data, size_t len) {
  memcpy(&s_out[s_len], data, len);
  s_len += len;
  s_out[s_len] = '\0';
  s_calls++;
}

PBL_TEST_SETUP(print) {
  s_out[0] = '\0';
  s_len = 0;
  s_calls = 0;
  pbl_print_set_output(prv_output);
}

PBL_TEST_TEARDOWN(print) {
  pbl_print_set_output(nullptr);
}

PBL_TEST(print, formats_into_one_write) {
  pbl_print("*** Booting %s %d ***\n", "v1", 2);
  pbl_test_assert_str_eq(s_out, "*** Booting v1 2 ***\n");
  pbl_test_assert_eq(s_calls, 1);
}

PBL_TEST(print, dropped_without_output) {
  pbl_print_set_output(nullptr);
  pbl_print("hidden\n");
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(print, empty_text_writes_nothing) {
  pbl_print("%s", "");
  pbl_test_assert_eq(s_calls, 0);
}

PBL_TEST(print, cut_at_127_bytes) {
  char line[200];

  memset(line, 'x', sizeof(line) - 1);
  line[sizeof(line) - 1] = '\0';
  pbl_print("%s", line);
  pbl_test_assert_eq(s_len, 127);
}
