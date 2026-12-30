/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#include <pbl/console/console.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/print.h>
#include <pbl/kernel/reboot.h>
#include <pbl/logging/backend.h>
#include <pbl/logging/logging.h>

#define CORE_NUMBER 0

#ifdef CONFIG_LOG
#define PANIC_LOG(file, line, fmt, ...) \
  pbl_log_sync(LOG_LEVEL_ALWAYS, file, line, fmt, ##__VA_ARGS__)
#else
#define PANIC_LOG(file, line, fmt, ...) pbl_print("%s:%d> " fmt "\n", file, line, ##__VA_ARGS__)
#endif

static void prv_panic_flush(void) {
#ifdef CONFIG_LOG
  pbl_log_panic();
#endif
#ifdef CONFIG_CONSOLE
  pbl_console_panic();
#endif
}

[[noreturn]] PBL_WEAK void pbl_fatal_error_handler(uintptr_t lr) {
  prv_panic_flush();
  pbl_reboot_emergency();
}

PBL_WEAK void pbl_fault_fatal_record(const struct pbl_fault_info *info) {
}

[[noreturn]] PBL_WEAK void pbl_fault_fatal_handler(const struct pbl_fault_info *info) {
  prv_panic_flush();
  pbl_reboot_emergency();
}

[[noreturn]] PBL_WEAK void pbl_fault_thread_handler(const struct pbl_fault_info *info) {
  pbl_fault_fatal_record(info);
  pbl_fault_fatal_handler(info);
}

[[noreturn]] static void prv_panic_vargs(const char *filename, int line, uintptr_t lr,
                                         const char *fmt, va_list args) {
  char buffer[160];

  vsnprintf(buffer, sizeof(buffer), fmt, args);
  PANIC_LOG(filename, line, "%s", buffer);

  pbl_fatal_error_handler(lr);
}

[[noreturn]] void pbl_panic_at(const char *filename, int line, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  prv_panic_vargs(filename, line, (uintptr_t)PBL_RETURN_ADDRESS(0), fmt, args);
}

[[noreturn]] void pbl_panic_bare_at(const char *filename, int line) {
  PANIC_LOG(filename, line, "*** PANIC");

  pbl_fatal_error_handler((uintptr_t)PBL_RETURN_ADDRESS(0));
}

[[noreturn]] void pbl_panic_hashed(uint32_t packed_loghash, ...) {
  uintptr_t lr = (uintptr_t)PBL_RETURN_ADDRESS(0);
  PBL_LOG_ALWAYS("PANIC at LR 0x%" PRIxPTR, lr);

  va_list args;
  va_start(args, packed_loghash);
  pbl_log_hashed_vargs(false, CORE_NUMBER, packed_loghash, args);
  va_end(args);

  pbl_fatal_error_handler(lr);
}

[[noreturn]] void pbl_panic_bare(void) {
  uintptr_t lr = (uintptr_t)PBL_RETURN_ADDRESS(0);
  PBL_LOG_ALWAYS("PANIC at LR 0x%" PRIxPTR, lr);

  pbl_fatal_error_handler(lr);
}
