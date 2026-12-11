/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/thread.h>

#include <kernel.h>
#include <pbl_test.h>

int main(int argc, char **argv);

// The memory the linker script lays out, each region followed by the next. The symbols are
// renamed by the build, as the host's own C runtime and linker define some of them.
#define STR(x) #x
#ifdef __APPLE__
#define SYM(name) "_" STR(name)
#else
#define SYM(name) STR(name)
#endif

#define REGION(start, end, init)                           \
  ".globl " SYM(start) "\n" SYM(start) ":\n.ascii \"" init \
                                       "\"\n.globl " SYM(end) "\n" SYM(end) ":\n"

__asm__(".data\n"
        ".p2align 3\n"
        ".globl " SYM(__data_load_start) "\n" SYM(__data_load_start) ":\n"
        ".ascii \"DATA\"\n"
        REGION(__data_start, __data_end, "????")
        ".globl " SYM(__ramfunc_load_start) "\n" SYM(__ramfunc_load_start) ":\n"
        ".ascii \"CODE\"\n"
        REGION(__ramfunc_start, __ramfunc_end, "????")
        REGION(__bss_start, __bss_end, "BBBB")
        REGION(__nocache_start, __nocache_end, "NNNN")
        ".text\n");

extern uint8_t __data_start[];
extern uint8_t __ramfunc_start[];
extern uint8_t __bss_start[];
extern uint8_t __nocache_start[];

static char s_log[256];
static char s_printed[128];
static struct pbl_thread_attr s_attr;
static int s_thread_ret;

static void prv_log(const char *str) {
  size_t len = strlen(s_log);

  snprintf(&s_log[len], sizeof(s_log) - len, "%s%s", (len > 0) ? " " : "", str);
}

void mpu_init(void) {
  prv_log("mpu");
}

void arch_early_init(void) {
  prv_log("arch");
}

void pbl_soc_early_init(void) {
  prv_log("soc");
}

void pbl_irq_init(void) {
  prv_log("irq");
}

void pbl_malloc_init(void) {
  prv_log("malloc");
}

void pbl_console_early_init(void) {
  prv_log("console");
}

void pbl_print(const char *fmt, ...) {
  va_list args;

  prv_log("print");
  va_start(args, fmt);
  vsnprintf(s_printed, sizeof(s_printed), fmt, args);
  va_end(args);
}

int pbl_thread_create(struct pbl_thread *t, const struct pbl_thread_attr *attr) {
  prv_log("thread");
  s_attr = *attr;
  return s_thread_ret;
}

void sys_workq_init(void) {
  prv_log("workq");
}

[[noreturn]] void pbl_kernel_start(void) {
  prv_log("start");
  pbl_test_panic();
  abort();
}

void pbl_log_init(void) {
  prv_log("log");
}

void pbl_task_wdt_init(void) {
  prv_log("wdt");
}

int pbl_device_init_all(void) {
  prv_log("devices");
  return -EIO;
}

static int prv_entry(void) {
  prv_log("entry");
  return 0;
}

PBL_TEST_SETUP(kernel_init) {
  s_log[0] = '\0';
  s_printed[0] = '\0';
  memset(&s_attr, 0, sizeof(s_attr));
  s_thread_ret = 0;
}

PBL_TEST(kernel_init, init) {
  pbl_test_assert_panic(kernel_init(prv_entry));
  pbl_test_assert_str_eq(s_log, "mpu arch soc irq malloc console print thread workq start");
  pbl_test_assert_str_eq(s_printed, "*** Booting PebbleOS v9.8.7-test ***\n");

  pbl_test_assert_str_eq(s_attr.name, "KernelMain");
  pbl_test_assert_eq(s_attr.prio, CONFIG_KERNEL_MAIN_THREAD_PRIO);
  pbl_test_assert(s_attr.privileged);
  pbl_test_assert(s_attr.stack != nullptr);
  pbl_test_assert_eq(s_attr.stack_size, CONFIG_KERNEL_MAIN_STACK_SIZE);
  pbl_test_assert_ptr_eq(s_attr.arg, (void *)prv_entry);
}

// The main thread brings up logging, the watchdog and the devices, then runs the entry, whatever
// the devices returned.
PBL_TEST(kernel_init, main_thread) {
  pbl_test_assert_panic(kernel_init(prv_entry));
  s_log[0] = '\0';

  s_attr.entry(s_attr.arg);
  pbl_test_assert_str_eq(s_log, "log wdt devices entry");
}

PBL_TEST(kernel_init, main_thread_fails) {
  s_thread_ret = -ENOMEM;
  pbl_test_assert_panic(kernel_init(prv_entry));
  pbl_test_assert_str_eq(s_log, "mpu arch soc irq malloc console print thread");
}

PBL_TEST(kernel_init, prep_c) {
  pbl_test_assert_panic(kernel_prep_c());
  pbl_test_assert_mem_eq(__data_start, "DATA", 4);
  pbl_test_assert_mem_eq(__ramfunc_start, "CODE", 4);
  pbl_test_assert_mem_eq(__bss_start, "\0\0\0\0", 4);
  pbl_test_assert_mem_eq(__nocache_start, "\0\0\0\0", 4);
  pbl_test_assert_ptr_eq(s_attr.arg, (void *)main);
}
