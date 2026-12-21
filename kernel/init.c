/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "kernel.h"

#include <stdint.h>
#include <string.h>

#include <pbl/console/console.h>
#include <pbl/device.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/print.h>
#include <pbl/logging/backend.h>
#include <pbl/logging/logging.h>
#include <pbl/task_wdt/task_wdt.h>
#include <pbl/version.h>

static struct pbl_thread s_main_thread;
PBL_THREAD_STACK_DEFINE(s_main_stack, CONFIG_KERNEL_MAIN_STACK_SIZE);

static void prv_main_entry(void *arg) {
  int (*entry)(void) = arg;

#ifdef CONFIG_LOG
  pbl_log_init();
#endif
#ifdef CONFIG_TASK_WDT
  pbl_task_wdt_init();
#endif
  (void)pbl_device_init_all();

  (void)entry();
}

void kernel_init(int (*entry)(void)) {
#ifdef CONFIG_MPU
  mpu_init();
#endif
  arch_early_init();
  pbl_soc_early_init();
  pbl_irq_init();
  pbl_malloc_init();
#ifdef CONFIG_CONSOLE
  pbl_console_early_init();
#endif

  pbl_print("*** Booting PebbleOS %s ***\n", PBL_VERSION_TAG);

  const struct pbl_thread_attr attr = {
    .name = "Main",
    .entry = prv_main_entry,
    .arg = (void *)entry,
    .prio = CONFIG_KERNEL_MAIN_THREAD_PRIO,
    .privileged = true,
    .stack = s_main_stack,
    .stack_size = sizeof(s_main_stack),
  };
  (void)pbl_thread_create(&s_main_thread, &attr);
  sys_workq_init();

  pbl_kernel_start();
}

#ifndef CONFIG_ARCH_POSIX
extern uint8_t __data_load_start[];
extern uint8_t __data_start[];
extern uint8_t __data_end[];
extern uint8_t __bss_start[];
extern uint8_t __bss_end[];
extern uint8_t __stacks_start[];
extern uint8_t __stacks_end[];
#ifdef CONFIG_KERNEL_NOCACHE
extern uint8_t __nocache_start[];
extern uint8_t __nocache_end[];
#endif

#ifdef CONFIG_RAMFUNC
extern uint8_t __ramfunc_load_start[];
extern uint8_t __ramfunc_start[];
extern uint8_t __ramfunc_end[];
#endif

extern int main(void);

// The bounds of a linker section are distinct objects, so compare them as addresses.
static size_t prv_size(const uint8_t *start, const uint8_t *end) {
  return (uintptr_t)end - (uintptr_t)start;
}

void kernel_prep_c(void) {
#ifdef CONFIG_XIP
  (void)memcpy(__data_start, __data_load_start, prv_size(__data_start, __data_end));
#ifdef CONFIG_RAMFUNC
  (void)memcpy(__ramfunc_start, __ramfunc_load_start, prv_size(__ramfunc_start, __ramfunc_end));
#endif
#endif
  (void)memset(__bss_start, 0, prv_size(__bss_start, __bss_end));
  (void)memset(__stacks_start, 0, prv_size(__stacks_start, __stacks_end));
#ifdef CONFIG_KERNEL_NOCACHE
  (void)memset(__nocache_start, 0, prv_size(__nocache_start, __nocache_end));
#endif

  kernel_init(main);
}
#endif
