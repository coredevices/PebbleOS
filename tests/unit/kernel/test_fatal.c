/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/reboot.h>
#include <pbl/logging/backend.h>
#include <pbl/logging/logging.h>

#include <pbl_test.h>

// The real panic path, ending in a reset that returns to the test.

static char s_sync_msg[256];
static const char *s_sync_file;
static int s_sync_line;
static uint8_t s_sync_level;
static int s_num_sync;
static char s_log_msg[256];
static int s_num_logs;
static int s_num_flushes;
static int s_num_resets;
static int s_num_hashed;
static uint32_t s_hash;
static int s_hash_args[2];

void pbl_log_sync(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
                  ...) {
  va_list args;

  s_num_sync++;
  s_sync_level = log_level;
  s_sync_file = src_filename;
  s_sync_line = src_line_number;
  va_start(args, fmt);
  vsnprintf(s_sync_msg, sizeof(s_sync_msg), fmt, args);
  va_end(args);
}

void pbl_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
  va_list args;

  s_num_logs++;
  va_start(args, fmt);
  vsnprintf(s_log_msg, sizeof(s_log_msg), fmt, args);
  va_end(args);
}

void pbl_log_hashed_vargs(const bool async, const uint32_t core_number,
                          const uint32_t packed_loghash, va_list fmt_args) {
  pbl_test_assert(!async);
  pbl_test_assert_eq(core_number, 0);
  s_num_hashed++;
  s_hash = packed_loghash;
  s_hash_args[0] = va_arg(fmt_args, int);
  s_hash_args[1] = va_arg(fmt_args, int);
}

void pbl_log_panic(void) {
  s_num_flushes++;
}

[[noreturn]] void pbl_reboot_emergency(void) {
  s_num_resets++;
  pbl_test_panic();
  abort();
}

PBL_TEST_SETUP(fatal) {
  s_sync_msg[0] = '\0';
  s_sync_file = nullptr;
  s_sync_line = 0;
  s_sync_level = 0;
  s_num_sync = 0;
  s_log_msg[0] = '\0';
  s_num_logs = 0;
  s_num_flushes = 0;
  s_num_resets = 0;
  s_num_hashed = 0;
  s_hash = 0;
  memset(s_hash_args, 0, sizeof(s_hash_args));
}

static void prv_check_reset(void) {
  pbl_test_assert_eq(s_num_flushes, 1);
  pbl_test_assert_eq(s_num_resets, 1);
}

PBL_TEST(fatal, panic_at) {
  pbl_test_assert_panic(pbl_panic_at("file.c", 12, "value %d %s", 42, "bad"));
  pbl_test_assert_eq(s_num_sync, 1);
  pbl_test_assert_eq(s_sync_level, LOG_LEVEL_ALWAYS);
  pbl_test_assert_str_eq(s_sync_file, "file.c");
  pbl_test_assert_eq(s_sync_line, 12);
  pbl_test_assert_str_eq(s_sync_msg, "value 42 bad");
  prv_check_reset();
}

PBL_TEST(fatal, panic_at_truncates) {
  char msg[200];

  memset(msg, 'm', sizeof(msg) - 1);
  msg[sizeof(msg) - 1] = '\0';
  pbl_test_assert_panic(pbl_panic_at("file.c", 1, "%s", msg));
  pbl_test_assert_eq(strlen(s_sync_msg), 159);
}

PBL_TEST(fatal, assert) {
  int x = 1;

  pbl_test_assert_panic(PBL_ASSERT(x == 2, "x is %d", x));
  pbl_test_assert_str_eq(s_sync_msg, "*** ASSERTION FAILED: x is 1");
  pbl_test_assert_str_eq(s_sync_file, "test_fatal.c");
  prv_check_reset();
}

PBL_TEST(fatal, panic_bare_at) {
  int x = 1;

  pbl_test_assert_panic(pbl_panic_bare_at("bare.c", 34));
  pbl_test_assert_str_eq(s_sync_file, "bare.c");
  pbl_test_assert_eq(s_sync_line, 34);
  pbl_test_assert_str_eq(s_sync_msg, "*** PANIC");
  prv_check_reset();

  s_num_flushes = 0;
  s_num_resets = 0;
  pbl_test_assert_panic(PBL_ASSERTN(x == 0));
  prv_check_reset();
}

PBL_TEST(fatal, panic_hashed) {
  pbl_test_assert_panic(pbl_panic_hashed(0xabcd1234, 7, -8));
  pbl_test_assert_eq(s_num_logs, 1);
  pbl_test_assert(strncmp(s_log_msg, "PANIC at LR 0x", 14) == 0);
  pbl_test_assert_eq(s_num_hashed, 1);
  pbl_test_assert_eq(s_hash, 0xabcd1234);
  pbl_test_assert_eq(s_hash_args[0], 7);
  pbl_test_assert_eq(s_hash_args[1], -8);
  prv_check_reset();
}

PBL_TEST(fatal, panic_bare) {
  pbl_test_assert_panic(pbl_panic_bare());
  pbl_test_assert_eq(s_num_logs, 1);
  pbl_test_assert(strncmp(s_log_msg, "PANIC at LR 0x", 14) == 0);
  pbl_test_assert_eq(s_num_sync, 0);
  prv_check_reset();
}

PBL_TEST(fatal, fatal_error_handler) {
  pbl_test_assert_panic(pbl_fatal_error_handler(0x1234));
  prv_check_reset();
}

PBL_TEST(fatal, fault_handlers) {
  const struct pbl_fault_info info = {.reason = PBL_FAULT_MEMORY, .pc = 0x10, .addr = 0x20};

  pbl_fault_fatal_record(&info);
  pbl_test_assert_eq(s_num_resets, 0);

  pbl_test_assert_panic(pbl_fault_fatal_handler(&info));
  prv_check_reset();

  s_num_flushes = 0;
  s_num_resets = 0;
  pbl_test_assert_panic(pbl_fault_thread_handler(&info));
  prv_check_reset();
}
