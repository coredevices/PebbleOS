/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/fatal.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/thread.h>

#include <pbl_test.h>

static int s_num_faults;
static uintptr_t s_fault_lr;

[[noreturn]] void pbl_fatal_error_handler(uintptr_t lr) {
  s_num_faults++;
  s_fault_lr = lr;
  pbl_test_panic();
  abort();
}

#ifdef CONFIG_USERSPACE
#define USER_SIZE 64U
#define USER_SP   16U

static struct pbl_thread s_thread;
struct pbl_thread *pbl_cur = &s_thread;
static uintptr_t s_caller_sp;
static char s_user[USER_SIZE];
static char s_kernel[USER_SIZE];

uintptr_t arch_syscall_caller_sp(void) {
  return s_caller_sp;
}
#endif

PBL_TEST_SETUP(syscall) {
  s_num_faults = 0;
  s_fault_lr = 0;
#ifdef CONFIG_USERSPACE
  s_thread.user_start = (uintptr_t)s_user;
  s_thread.user_end = (uintptr_t)&s_user[USER_SIZE];
  s_caller_sp = (uintptr_t)&s_user[USER_SP];
  memset(s_user, 0, sizeof(s_user));
#endif
}

// The default exit hook does nothing.
PBL_TEST(syscall, exit_hook) {
  pbl_kernel_syscall_exit();
  pbl_test_assert_eq(s_num_faults, 0);
}

PBL_TEST(syscall, fail) {
  pbl_test_assert_panic(pbl_syscall_fail());
  pbl_test_assert_eq(s_num_faults, 1);
  pbl_test_assert(s_fault_lr != 0);
}

#ifndef CONFIG_USERSPACE

PBL_TEST(syscall, any_pointer_is_the_callers) {
  char buf[4];

  pbl_test_assert(pbl_user_access_ok(buf, sizeof(buf)));
  pbl_test_assert(pbl_user_access_ok(nullptr, SIZE_MAX));
  pbl_syscall_verify_user(buf, sizeof(buf));
  pbl_test_assert_eq(s_num_faults, 0);
}

PBL_TEST(syscall, strnlen) {
  const char str[] = "abc";

  pbl_test_assert_eq(pbl_user_strnlen(str, 10), 3);
  pbl_test_assert_eq(pbl_user_strnlen(str, 3), 3);
  pbl_test_assert_eq(pbl_user_strnlen(str, 2), -EFAULT);
  pbl_test_assert_eq(pbl_user_strnlen(str, SIZE_MAX), 3);
  pbl_test_assert_eq(pbl_user_strnlen("", 0), 0);
}

PBL_TEST(syscall, copy) {
  char src[4] = "xyz";
  char dst[4] = {0};
  struct pbl_syscall_copy_out out = {.dst = dst, .src = "ab", .num_bytes = 3};

  pbl_test_assert_eq(pbl_user_copy_from(dst, src, sizeof(src)), 0);
  pbl_test_assert_str_eq(dst, "xyz");
  pbl_test_assert_eq(pbl_user_copy_to(dst, "123", 4), 0);
  pbl_test_assert_str_eq(dst, "123");

  pbl_syscall_copy_out(&out);
  pbl_test_assert_str_eq(dst, "ab");

  // Nowhere to copy to is not an error.
  out.dst = nullptr;
  pbl_syscall_copy_out(&out);
  pbl_test_assert_eq(s_num_faults, 0);
}

#else

PBL_TEST(syscall, access) {
  // From the caller's stack pointer to the end of its memory.
  pbl_test_assert(pbl_user_access_ok(&s_user[USER_SP], USER_SIZE - USER_SP));
  pbl_test_assert(pbl_user_access_ok(&s_user[USER_SIZE - 1], 1));
  pbl_test_assert(pbl_user_access_ok(&s_user[USER_SIZE], 0));
  pbl_test_assert(!pbl_user_access_ok(&s_user[USER_SP], USER_SIZE - USER_SP + 1));
  pbl_test_assert(!pbl_user_access_ok(&s_user[USER_SIZE - 1], 2));
  pbl_test_assert(!pbl_user_access_ok(&s_user[USER_SIZE], 1));
  pbl_test_assert(!pbl_user_access_ok(s_kernel, 1));
  pbl_test_assert(!pbl_user_access_ok(&s_kernel[USER_SIZE - 1], 1));

  // Below the stack pointer is the unused stack or its guard.
  pbl_test_assert(!pbl_user_access_ok(&s_user[USER_SP - 1], 1));
  pbl_test_assert(!pbl_user_access_ok(s_user, 1));

  // A stack pointer outside of the caller's memory gives access to nothing.
  s_caller_sp = (uintptr_t)s_kernel;
  pbl_test_assert(!pbl_user_access_ok(&s_user[USER_SP], 1));
}

PBL_TEST(syscall, no_user_memory) {
  s_thread.user_start = 0;
  s_thread.user_end = 0;
  pbl_test_assert(!pbl_user_access_ok(&s_user[USER_SP], 1));
  pbl_test_assert_eq(pbl_user_strnlen(&s_user[USER_SP], 4), -EFAULT);
}

PBL_TEST(syscall, strnlen) {
  char *str = &s_user[USER_SP + 4];

  strcpy(str, "hello");
  pbl_test_assert_eq(pbl_user_strnlen(str, 100), 5);
  pbl_test_assert_eq(pbl_user_strnlen(str, 5), 5);
  pbl_test_assert_eq(pbl_user_strnlen(str, 4), -EFAULT);
  pbl_test_assert_eq(pbl_user_strnlen(str, SIZE_MAX), 5);

  // A string running off the end of the caller's memory is not read past it.
  memset(&s_user[USER_SIZE - 8], 'x', 8);
  pbl_test_assert_eq(pbl_user_strnlen(&s_user[USER_SIZE - 8], 100), -EFAULT);
  pbl_test_assert_eq(pbl_user_strnlen(&s_user[USER_SIZE - 8], 3), -EFAULT);

  pbl_test_assert_eq(pbl_user_strnlen(&s_user[USER_SP - 1], 100), -EFAULT);
  pbl_test_assert_eq(pbl_user_strnlen(s_kernel, 100), -EFAULT);
}

PBL_TEST(syscall, verify_user) {
  pbl_syscall_verify_user(&s_user[USER_SP], 8);
  pbl_test_assert_eq(s_num_faults, 0);

  pbl_test_assert_panic(pbl_syscall_verify_user(s_kernel, 8));
  pbl_test_assert_eq(s_num_faults, 1);
}

PBL_TEST(syscall, copy) {
  char *user = &s_user[USER_SP];
  char buf[8] = "kernel";

  pbl_test_assert_eq(pbl_user_copy_to(user, buf, 7), 0);
  pbl_test_assert_str_eq(user, "kernel");
  strcpy(user, "user");
  pbl_test_assert_eq(pbl_user_copy_from(buf, user, 5), 0);
  pbl_test_assert_str_eq(buf, "user");

  pbl_test_assert_eq(pbl_user_copy_to(s_kernel, buf, 1), -EFAULT);
  pbl_test_assert_eq(pbl_user_copy_from(buf, s_kernel, 1), -EFAULT);
  pbl_test_assert_eq(pbl_user_copy_from(buf, &s_user[USER_SIZE - 1], 2), -EFAULT);
  pbl_test_assert_str_eq(buf, "user");
}

PBL_TEST(syscall, copy_out) {
  struct pbl_syscall_copy_out out = {.dst = &s_user[USER_SP], .src = "out", .num_bytes = 4};

  pbl_syscall_copy_out(&out);
  pbl_test_assert_str_eq(&s_user[USER_SP], "out");

  out.dst = nullptr;
  pbl_syscall_copy_out(&out);
  pbl_test_assert_eq(s_num_faults, 0);

  out.dst = s_kernel;
  pbl_test_assert_panic(pbl_syscall_copy_out(&out));
  pbl_test_assert_eq(s_num_faults, 1);
  pbl_test_assert_eq(s_kernel[0], '\0');
}

#endif
