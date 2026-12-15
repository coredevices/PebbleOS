/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/syscall.h>

#include <logging/logging_private.h>
#include <pebble/applib/app_logging.h>

PBL_SYSCALL(void, sys_pbl_log, (VAL, LogBinaryMessage *, log_message), (VAL, uint32_t, flags)) {
  // log_message points at a struct whose trailing message[] is sized by the
  // embedded message_length byte. Without a check, an app can hand us any
  // kernel address: log_level and message_length steer the formatting code,
  // and the flash backend ends up writing `sizeof(*log_message) +
  // message_length` bytes straight from that address to the flash log channel
  // — a generic kernel-memory exfiltration primitive.
  if (from_user) {
    kernel_pbl_log_verify_user(log_message);
  }
  kernel_pbl_log(log_message, flags);
}

PBL_SYSCALL(void, sys_app_log, (VAL, size_t, length), (IN_BUF, void *, log_buffer, length)) {
  AppLogBinaryMessage *message = log_buffer;

  if (from_user) {
    if (length < sizeof(*message)) {
      pbl_syscall_fail();
    }
    kernel_pbl_log_verify_user(&message->log_msg);
  }

  kernel_pbl_log_app(&message->log_msg, (const uint8_t *)&message->uuid);
}
