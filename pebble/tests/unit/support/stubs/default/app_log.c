/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <assert.h>
#include <stdarg.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>

void stub_log_internal(uint8_t log_level, const char *src_filename, int src_line_number,
                       const char *fmt, va_list args);

PBL_WEAK void reset_due_to_software_failure() {
  assert(0);
}

PBL_WEAK void app_log_vargs(uint8_t log_level, const char *src_filename, int src_line_number,
                            const char *fmt, va_list args) {
  stub_log_internal(log_level, src_filename, src_line_number, fmt, args);
}

PBL_WEAK void app_log(uint8_t log_level, const char *src_filename, int src_line_number,
                      const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  stub_log_internal(log_level, src_filename, src_line_number, fmt, args);
  va_end(args);
}
