/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <time.h>

#include <pbl/kernel/syscall.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/timezone.h>
#include <pbl/kernel/types.h>
#include <pbl/logging/logging.h>
#include <pbl/util/string.h>

#include <logging/logging_private.h>
#include <pebble/applib/app_logging.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/services/time.h>
#include <pebble/syscall/syscall.h>

PBL_SYSCALL(int, sys_test, (VAL, int, arg)) {
  uint32_t ipsr = 0;
#ifdef __arm__
  __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
#endif

  PBL_LOG_DBG("Inside test kernel function! Privileged? %s Arg %u IPSR: %" PRIu32,
              bool_to_str(!pbl_is_user_context()), arg, ipsr);

  return arg * 2;
}

PBL_SYSCALL(time_t, sys_get_time) {
  return pbl_realtime();
}

PBL_SYSCALL(void, sys_get_time_ms, (OUT, time_t *, t), (OUT, uint16_t *, out_ms)) {
  uint64_t now_ms = pbl_realtime_ms();

  *t = (time_t)(now_ms / 1000U);
  *out_ms = (uint16_t)(now_ms % 1000U);
}

PBL_SYSCALL(uint64_t, sys_get_ticks) {
  return pbl_uptime_ticks();
}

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

PBL_SYSCALL(void, sys_copy_timezone_abbr, (OUT_BUF, char *, timezone_abbr, PBL_TZ_LEN),
            (VAL, time_t, time)) {
  pbl_tz_abbr(timezone_abbr, time);
}

PBL_SYSCALL(struct pbl_tm *, sys_gmtime_r, (IN, const time_t *, timep),
            (OUT_BUF, struct pbl_tm *, result, sizeof(*result))) {
  return pbl_gmtime_r(timep, result);
}

PBL_SYSCALL(struct pbl_tm *, sys_localtime_r, (IN, const time_t *, timep),
            (OUT_BUF, struct pbl_tm *, result, sizeof(*result))) {
  pbl_localtime_r(timep, result);
  if (result->tm_isdst > 0 && process_manager_expects_legacy_tm_gmtoff()) {
    result->tm_gmtoff -= pbl_tz_dst_offset();
  }
  return result;
}

//! System call to exit an application gracefully.
PBL_SYSCALL_NORETURN(sys_exit) {
  process_manager_task_exit();
}

PBL_SYSCALL(void, sys_psleep, (VAL, int, millis)) {
  pbl_thread_sleep(PBL_MSEC(millis));
}
