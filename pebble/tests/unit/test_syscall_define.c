/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/syscall.h>

#include <fake_pebble_tasks.h>
#include <pbl_test.h>
#include <stubs_syscall_internal.h>

// Fakes
///////////////////////////////////////////////////////////

static uint8_t s_user_mem[256];
static uint8_t s_kernel_mem[256];
static bool s_elevated;

static bool prv_in_user(const void *buf, size_t num_bytes) {
  const uintptr_t start = (uintptr_t)s_user_mem;
  const uintptr_t end = start + sizeof(s_user_mem);
  const uintptr_t p = (uintptr_t)buf;
  return p >= start && p <= end && num_bytes <= end - p;
}

bool arch_syscall_returns_to_user(void *ret_addr) {
  return s_elevated;
}

void pbl_syscall_verify_user(const void *buf, size_t num_bytes) {
  if (!prv_in_user(buf, num_bytes)) {
    pbl_syscall_fail();
  }
}

int pbl_user_copy_from(void *dst, const void *src, size_t num_bytes) {
  if (!prv_in_user(src, num_bytes)) {
    return -EFAULT;
  }
  memcpy(dst, src, num_bytes);
  return 0;
}

int pbl_user_copy_to(void *dst, const void *src, size_t num_bytes) {
  if (!prv_in_user(dst, num_bytes)) {
    return -EFAULT;
  }
  memcpy(dst, src, num_bytes);
  return 0;
}

int pbl_user_strnlen(const char *str, size_t max) {
  if (!prv_in_user(str, 0)) {
    return -EFAULT;
  }
  size_t window = (size_t)(s_user_mem + sizeof(s_user_mem) - (const uint8_t *)str);
  if (max < window) {
    window = max + 1;
  }
  const char *nul = memchr(str, '\0', window);
  return (nul == nullptr) ? -EFAULT : (int)(nul - str);
}

// Syscalls under test
///////////////////////////////////////////////////////////

typedef struct {
  int a;
  int b;
} Pair;

static const void *s_handler_arg;
static int s_handler_calls;

PBL_SYSCALL(int, sys_test_val, (VAL, int, a), (VAL, int, b)) {
  s_handler_calls++;
  return a - b;
}

PBL_SYSCALL(int, sys_test_in, (IN, const Pair *, p)) {
  s_handler_calls++;
  s_handler_arg = p;
  return p->a + p->b;
}

PBL_SYSCALL(void, sys_test_out, (OUT, Pair *, p)) {
  s_handler_calls++;
  s_handler_arg = p;
  p->a = 7;
}

PBL_SYSCALL(bool, sys_test_out_opt, (OUT_OPT, Pair *, p)) {
  s_handler_calls++;
  s_handler_arg = p;
  if (p == nullptr) {
    return false;
  }
  p->b = 9;
  return true;
}

PBL_SYSCALL(size_t, sys_test_buf, (IN_BUF, const void *, buf, len), (VAL, size_t, len)) {
  s_handler_calls++;
  s_handler_arg = buf;
  return len;
}

PBL_SYSCALL(size_t, sys_test_str, (STR, const char *, str)) {
  s_handler_calls++;
  s_handler_arg = str;
  return strlen(str);
}

PBL_SYSCALL(size_t, sys_test_array, (IN_ARRAY, const uint32_t *, items, count),
            (VAL, size_t, count)) {
  s_handler_calls++;
  s_handler_arg = items;
  return count;
}

PBL_SYSCALL(size_t, sys_test_strn, (STRN, const char *, str, 5)) {
  s_handler_calls++;
  return strlen(str);
}

PBL_SYSCALL_NORETURN(sys_test_noreturn, (VAL, int, code)) {
  exit(code);
}

PBL_SYSCALL(bool, sys_test_from_user) {
  return from_user;
}

// Tests
///////////////////////////////////////////////////////////

static void prv_call_from(PebbleTask task) {
  s_elevated = true;
  stub_pebble_tasks_set_current(task);
}

PBL_TEST_SETUP(syscall_define) {
  memset(s_user_mem, 0, sizeof(s_user_mem));
  memset(s_kernel_mem, 0, sizeof(s_kernel_mem));
  s_elevated = false;
  s_handler_arg = nullptr;
  s_handler_calls = 0;
  stub_pebble_tasks_set_current(PebbleTask_KernelMain);
}

PBL_TEST(syscall_define, kernel_callers_skip_checks) {
  Pair *p = (Pair *)s_kernel_mem;
  *p = (Pair){.a = 1, .b = 2};

  pbl_test_assert_eq(sys_test_in(p), 3);
  pbl_test_assert(s_handler_arg == p);

  sys_test_out(p);
  pbl_test_assert(s_handler_arg == p);
  pbl_test_assert_eq(p->a, 7);

  pbl_test_assert_eq(sys_test_buf(s_kernel_mem, sizeof(s_kernel_mem)), sizeof(s_kernel_mem));
}

PBL_TEST(syscall_define, val) {
  prv_call_from(PebbleTask_App);
  pbl_test_assert_eq(sys_test_val(5, 3), 2);
}

PBL_TEST(syscall_define, in_is_copied) {
  Pair *p = (Pair *)s_user_mem;
  *p = (Pair){.a = 1, .b = 2};

  prv_call_from(PebbleTask_App);
  pbl_test_assert_eq(sys_test_in(p), 3);
  pbl_test_assert(s_handler_arg != nullptr);
  pbl_test_assert(s_handler_arg != p);
}

PBL_TEST(syscall_define, in_rejects_bad_pointers) {
  prv_call_from(PebbleTask_App);
  pbl_test_assert_panic(sys_test_in((const Pair *)s_kernel_mem));
  pbl_test_assert_panic(sys_test_in(nullptr));
  pbl_test_assert_panic(sys_test_in((const Pair *)(s_user_mem + sizeof(s_user_mem) - 4)));
  pbl_test_assert_eq(s_handler_calls, 0);
}

PBL_TEST(syscall_define, out_is_copied_back) {
  Pair *p = (Pair *)s_user_mem;
  *p = (Pair){.a = 1, .b = 2};

  prv_call_from(PebbleTask_App);
  sys_test_out(p);
  pbl_test_assert(s_handler_arg != p);
  pbl_test_assert_eq(p->a, 7);
  // Bytes the handler does not write keep the caller's values.
  pbl_test_assert_eq(p->b, 2);
}

PBL_TEST(syscall_define, out_rejects_bad_pointers) {
  prv_call_from(PebbleTask_App);
  pbl_test_assert_panic(sys_test_out((Pair *)s_kernel_mem));
  pbl_test_assert_panic(sys_test_out(nullptr));
  pbl_test_assert_eq(s_handler_calls, 0);
  pbl_test_assert_eq(((Pair *)s_kernel_mem)->a, 0);
}

PBL_TEST(syscall_define, out_opt) {
  Pair *p = (Pair *)s_user_mem;
  *p = (Pair){.a = 1, .b = 2};

  prv_call_from(PebbleTask_App);
  pbl_test_assert(sys_test_out_opt(p));
  pbl_test_assert_eq(p->a, 1);
  pbl_test_assert_eq(p->b, 9);

  pbl_test_assert(!sys_test_out_opt(nullptr));
  pbl_test_assert(s_handler_arg == nullptr);

  pbl_test_assert_panic(sys_test_out_opt((Pair *)s_kernel_mem));
}

PBL_TEST(syscall_define, buf_is_borrowed) {
  prv_call_from(PebbleTask_App);
  pbl_test_assert_eq(sys_test_buf(s_user_mem, sizeof(s_user_mem)), sizeof(s_user_mem));
  pbl_test_assert(s_handler_arg == s_user_mem);
}

PBL_TEST(syscall_define, buf_rejects_bad_ranges) {
  prv_call_from(PebbleTask_App);
  pbl_test_assert_panic(sys_test_buf(s_kernel_mem, 1));
  pbl_test_assert_panic(sys_test_buf(s_user_mem, sizeof(s_user_mem) + 1));
  pbl_test_assert_panic(sys_test_buf(s_user_mem + 16, SIZE_MAX - 8));
  pbl_test_assert_eq(s_handler_calls, 0);
}

PBL_TEST(syscall_define, str) {
  strcpy((char *)s_user_mem, "hello");

  prv_call_from(PebbleTask_Worker);
  pbl_test_assert_eq(sys_test_str((const char *)s_user_mem), 5);
  pbl_test_assert(s_handler_arg == s_user_mem);
}

PBL_TEST(syscall_define, str_rejects_unterminated) {
  memset(s_user_mem, 'x', sizeof(s_user_mem));
  strcpy((char *)s_kernel_mem, "kernel");

  prv_call_from(PebbleTask_App);
  pbl_test_assert_panic(sys_test_str((const char *)s_user_mem));
  pbl_test_assert_panic(sys_test_str((const char *)s_kernel_mem));
  pbl_test_assert_eq(s_handler_calls, 0);
}

PBL_TEST(syscall_define, array) {
  prv_call_from(PebbleTask_App);
  pbl_test_assert_eq(sys_test_array((const uint32_t *)s_user_mem, 64), 64);
  pbl_test_assert(s_handler_arg == s_user_mem);
}

PBL_TEST(syscall_define, array_rejects_bad_counts) {
  prv_call_from(PebbleTask_App);
  pbl_test_assert_panic(sys_test_array((const uint32_t *)s_user_mem, 65));
  // count * sizeof(uint32_t) wraps around to a small size.
  pbl_test_assert_panic(sys_test_array((const uint32_t *)s_user_mem, SIZE_MAX / 4 + 2));
  pbl_test_assert_panic(sys_test_array((const uint32_t *)s_kernel_mem, 1));
  pbl_test_assert_eq(s_handler_calls, 0);
}

PBL_TEST(syscall_define, strn) {
  prv_call_from(PebbleTask_App);
  strcpy((char *)s_user_mem, "12345");
  pbl_test_assert_eq(sys_test_strn((const char *)s_user_mem), 5);

  strcpy((char *)s_user_mem, "123456");
  pbl_test_assert_panic(sys_test_strn((const char *)s_user_mem));
  pbl_test_assert_eq(s_handler_calls, 1);
}

PBL_TEST(syscall_define, from_user) {
  pbl_test_assert(!sys_test_from_user());

  prv_call_from(PebbleTask_App);
  pbl_test_assert(sys_test_from_user());
}
