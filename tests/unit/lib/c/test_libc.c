/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/fatal.h>
#include <pbl/logging/logging.h>
#include <pbl/util/assert.h>
#include <pbl/util/logging.h>

#include <pbl_test.h>

void __assert_func(const char *file, int line, const char *func, const char *e);

static char s_logs[4][128];
static int s_num_logs;
static uint8_t s_log_level;
static const char *s_panic_file;
static int s_panic_line;
static char s_panic_msg[128];

void pbl_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
  va_list args;

  pbl_test_assert(s_num_logs < 4);
  s_log_level = log_level;
  va_start(args, fmt);
  vsnprintf(s_logs[s_num_logs++], sizeof(s_logs[0]), fmt, args);
  va_end(args);
}

[[noreturn]] void pbl_panic_at(const char *filename, int line, const char *fmt, ...) {
  va_list args;

  s_panic_file = filename;
  s_panic_line = line;
  va_start(args, fmt);
  vsnprintf(s_panic_msg, sizeof(s_panic_msg), fmt, args);
  va_end(args);

  pbl_test_panic();
  abort();
}

[[noreturn]] void pbl_panic_bare_at(const char *filename, int line) {
  s_panic_file = filename;
  s_panic_line = line;

  pbl_test_panic();
  abort();
}

PBL_TEST_SETUP(libc) {
  memset(s_logs, 0, sizeof(s_logs));
  s_num_logs = 0;
  s_log_level = 0;
  s_panic_file = nullptr;
  s_panic_line = 0;
  s_panic_msg[0] = '\0';
}

PBL_TEST(libc, util_log) {
  util_log("file.c", 12, "hello %s");
  pbl_test_assert_eq(s_num_logs, 1);
  pbl_test_assert_eq(s_log_level, LOG_LEVEL_INFO);
  // The string is a message, not a format.
  pbl_test_assert_str_eq(s_logs[0], "hello %s");
}

PBL_TEST(libc, util_assertion_failed) {
  pbl_test_assert_panic(util_assertion_failed("util.c", 34));
  pbl_test_assert_str_eq(s_panic_file, "util.c");
  pbl_test_assert_eq(s_panic_line, 34);
}

PBL_TEST(libc, assert_func) {
  pbl_test_assert_panic(__assert_func("main.c", 56, "main", "x == 1"));
  pbl_test_assert_eq(s_num_logs, 2);
  pbl_test_assert_str_eq(s_logs[0], "assert in main.c:56");
  pbl_test_assert_str_eq(s_logs[1], "main, expr: x == 1");
  pbl_test_assert(strstr(s_panic_msg, "libc assert()") != nullptr);
}
