/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/fatal.h>

#include <pbl_test.h>

PBL_WEAK [[noreturn]] void pbl_panic_at(const char *filename, int line_number, const char *message,
                                        ...) {
  va_list ap;

  pbl_test_panic();

  va_start(ap, message);
  printf("*** ASSERTION FAILED: %s:%u\n", filename, line_number);
  if (message) {
    vprintf(message, ap);
  }
  va_end(ap);
  printf("\n");

  pbl_test_fail_at(filename, line_number, "panic");
  while (1)
    ;
}

PBL_WEAK [[noreturn]] void util_assertion_failed(const char *filename, int line) {
  pbl_panic_at(filename, line, nullptr);
}

PBL_WEAK [[noreturn]] void pbl_panic_bare_at(const char *filename, int line_number) {
  pbl_panic_at(filename, line_number, nullptr);
}

PBL_WEAK [[noreturn]] void pbl_fatal_error_handler(uintptr_t lr) {
  pbl_panic_at(__FILE__, __LINE__, nullptr);
}
