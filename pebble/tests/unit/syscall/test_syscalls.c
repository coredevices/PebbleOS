/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "stubs_syscall_internal.h"

#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/kernel/timezone.h>
#include <pbl/util/time.h>

#include <applib/app_logging.h>
#include <fff.h>
#include <logging/logging_private.h>
#include <pbl_test.h>
#include <process_management/process_manager.h>
#include <syscall/syscall.h>

DEFINE_FFF_GLOBALS;

FAKE_VALUE_FUNC(time_t, pbl_realtime);
FAKE_VALUE_FUNC(uint64_t, pbl_realtime_ms);
FAKE_VALUE_FUNC(uint64_t, pbl_uptime_ticks);
FAKE_VOID_FUNC(kernel_pbl_log_verify_user, const LogBinaryMessage *);
FAKE_VOID_FUNC(kernel_pbl_log, LogBinaryMessage *, uint32_t);
FAKE_VOID_FUNC(kernel_pbl_log_app, LogBinaryMessage *, const uint8_t *);
FAKE_VOID_FUNC(pbl_tz_abbr, char *, time_t);
FAKE_VALUE_FUNC(bool, process_manager_expects_legacy_tm_gmtoff);
FAKE_VALUE_FUNC(int32_t, pbl_tz_dst_offset);
FAKE_VOID_FUNC(pbl_thread_sleep, pbl_timeout_t);

#define FAKES(FAKE)                              \
  FAKE(pbl_realtime)                             \
  FAKE(pbl_realtime_ms)                          \
  FAKE(pbl_uptime_ticks)                         \
  FAKE(kernel_pbl_log_verify_user)               \
  FAKE(kernel_pbl_log)                           \
  FAKE(kernel_pbl_log_app)                       \
  FAKE(pbl_tz_abbr)                              \
  FAKE(process_manager_expects_legacy_tm_gmtoff) \
  FAKE(pbl_tz_dst_offset)                        \
  FAKE(pbl_thread_sleep)

static bool s_from_user;

bool arch_syscall_returns_to_user(void *ret_addr) {
  return s_from_user;
}

static int s_num_exits;

[[noreturn]] void process_manager_task_exit(void) {
  s_num_exits++;
  pbl_test_panic();
  pbl_test_fail("unexpected exit");
  abort();
}

static bool s_dst;

struct pbl_tm *pbl_localtime_r(const time_t *timep, struct pbl_tm *result) {
  pbl_gmtime_r(timep, result);
  result->tm_gmtoff = 3600 + (s_dst ? 3600 : 0);
  result->tm_isdst = s_dst;
  return result;
}

PBL_TEST_SETUP(syscalls) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  stubs_syscall_init();
  s_from_user = false;
  s_num_exits = 0;
  s_dst = false;
}

PBL_TEST(syscalls, test) {
  pbl_test_assert_eq(sys_test(21), 42);
  s_from_user = true;
  pbl_test_assert_eq(sys_test(-4), -8);
}

PBL_TEST(syscalls, time) {
  pbl_realtime_fake.return_val = 1700000000;
  pbl_uptime_ticks_fake.return_val = 123456789ULL;
  s_from_user = true;
  pbl_test_assert_eq(sys_get_time(), 1700000000);
  pbl_test_assert_eq(sys_get_ticks(), 123456789ULL);
}

PBL_TEST(syscalls, time_ms) {
  pbl_realtime_ms_fake.return_val = 1700000000123ULL;
  s_from_user = true;
  time_t t = 0;
  uint16_t ms = 0;
  sys_get_time_ms(&t, &ms);
  pbl_test_assert_eq(t, 1700000000);
  pbl_test_assert_eq(ms, 123);

  pbl_test_assert_panic(sys_get_time_ms(nullptr, &ms));
  assert_syscall_failed();
  stubs_syscall_init();
  pbl_test_assert_panic(sys_get_time_ms(&t, nullptr));
  assert_syscall_failed();
}

PBL_TEST(syscalls, pbl_log_verified_from_user) {
  LogBinaryMessage msg = {};
  sys_pbl_log(&msg, 3);
  pbl_test_assert_eq(kernel_pbl_log_verify_user_fake.call_count, 0);
  pbl_test_assert_ptr_eq(kernel_pbl_log_fake.arg0_val, &msg);
  pbl_test_assert_eq(kernel_pbl_log_fake.arg1_val, 3);

  s_from_user = true;
  sys_pbl_log(&msg, 0);
  pbl_test_assert_eq(kernel_pbl_log_verify_user_fake.call_count, 1);
  pbl_test_assert_ptr_eq(kernel_pbl_log_verify_user_fake.arg0_val, &msg);
  pbl_test_assert_eq(kernel_pbl_log_fake.call_count, 2);
}

PBL_TEST(syscalls, app_log) {
  AppLogBinaryMessage msg = {.uuid = {0x42}};
  sys_app_log(0, &msg);
  pbl_test_assert_eq(kernel_pbl_log_verify_user_fake.call_count, 0);
  pbl_test_assert_ptr_eq(kernel_pbl_log_app_fake.arg0_val, &msg.log_msg);
  pbl_test_assert_ptr_eq(kernel_pbl_log_app_fake.arg1_val, (const uint8_t *)&msg.uuid);

  s_from_user = true;
  sys_app_log(sizeof(msg), &msg);
  pbl_test_assert_ptr_eq(kernel_pbl_log_verify_user_fake.arg0_val, &msg.log_msg);
  pbl_test_assert_eq(kernel_pbl_log_app_fake.call_count, 2);
}

PBL_TEST(syscalls, app_log_rejected) {
  AppLogBinaryMessage msg = {};
  s_from_user = true;
  pbl_test_assert_panic(sys_app_log(sizeof(msg) - 1, &msg));
  assert_syscall_failed();
  stubs_syscall_init();
  pbl_test_assert_panic(sys_app_log(sizeof(msg), nullptr));
  assert_syscall_failed();
  pbl_test_assert_eq(kernel_pbl_log_app_fake.call_count, 0);
}

PBL_TEST(syscalls, timezone_abbr) {
  char abbr[PBL_TZ_LEN];
  s_from_user = true;
  sys_copy_timezone_abbr(abbr, 77);
  pbl_test_assert_ptr_eq(pbl_tz_abbr_fake.arg0_val, abbr);
  pbl_test_assert_eq(pbl_tz_abbr_fake.arg1_val, 77);

  pbl_test_assert_panic(sys_copy_timezone_abbr(nullptr, 77));
  assert_syscall_failed();
}

PBL_TEST(syscalls, gmtime) {
  const time_t t = 86400 * 365;
  struct pbl_tm tm = {};
  s_from_user = true;
  pbl_test_assert_ptr_eq(sys_gmtime_r(&t, &tm), &tm);
  pbl_test_assert_eq(tm.tm_year, 71);
  pbl_test_assert_eq(tm.tm_yday, 0);

  pbl_test_assert_panic(sys_gmtime_r(nullptr, &tm));
  assert_syscall_failed();
  stubs_syscall_init();
  pbl_test_assert_panic(sys_gmtime_r(&t, nullptr));
  assert_syscall_failed();
}

PBL_TEST(syscalls, localtime) {
  const time_t t = 1700000000;
  struct pbl_tm tm = {};
  pbl_test_assert_ptr_eq(sys_localtime_r(&t, &tm), &tm);
  pbl_test_assert_eq(tm.tm_gmtoff, 3600);

  // Apps built before the DST fix expect the offset without DST.
  s_dst = true;
  pbl_tz_dst_offset_fake.return_val = 3600;
  sys_localtime_r(&t, &tm);
  pbl_test_assert_eq(tm.tm_gmtoff, 7200);
  process_manager_expects_legacy_tm_gmtoff_fake.return_val = true;
  sys_localtime_r(&t, &tm);
  pbl_test_assert_eq(tm.tm_gmtoff, 3600);

  s_from_user = true;
  pbl_test_assert_panic(sys_localtime_r(nullptr, &tm));
  assert_syscall_failed();
}

PBL_TEST(syscalls, exit) {
  s_from_user = true;
  pbl_test_assert_panic(sys_exit());
  pbl_test_assert_eq(s_num_exits, 1);
}

PBL_TEST(syscalls, psleep) {
  s_from_user = true;
  sys_psleep(250);
  pbl_test_assert_eq(pbl_thread_sleep_fake.arg0_val.ticks, PBL_MSEC(250).ticks);
}
