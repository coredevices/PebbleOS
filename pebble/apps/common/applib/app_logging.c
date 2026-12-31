/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>
#include <stdint.h>

#include <pbl/logging/logging.h>

#include <pebble/applib/app_logging.h>
#include <pebble/syscalls.h>

void app_log_vargs(uint8_t log_level, const char *src_filename, int src_line_number,
                   const char *fmt, va_list args) {
  char log_buffer[LOG_BUFFER_LENGTH];
  static_assert(sizeof(log_buffer) > sizeof(AppLogBinaryMessage),
                "log_buffer too small for AppLogBinaryMessage");
  static_assert(APP_LOG_FILE_NAME_MAX_LENGTH == sizeof(((LogBinaryMessage *)0)->filename) - 1);
  static_assert(APP_LOG_MESSAGE_MAX_LENGTH == sizeof(log_buffer) - sizeof(AppLogBinaryMessage) - 1);

  AppLogBinaryMessage *msg = (AppLogBinaryMessage *)log_buffer;
  sys_get_app_uuid(&msg->uuid);
  const size_t log_msg_offset = offsetof(AppLogBinaryMessage, log_msg);
  int bin_msg_length =
      pbl_log_binary_format((char *)&msg->log_msg, sizeof(log_buffer) - log_msg_offset, log_level,
                            src_filename, src_line_number, fmt, args);
  sys_app_log(log_msg_offset + bin_msg_length, log_buffer);
}

void app_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
  va_list args;
  va_start(args, fmt);
  app_log_vargs(log_level, src_filename, src_line_number, fmt, args);
  va_end(args);
}
