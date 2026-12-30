/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SHELL

#include "flash.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/shell/shell.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/time.h>

#include <logging/logging_private.h>

static const struct pbl_shell *s_dump_sh;

static bool prv_dump_line_cb(uint8_t *msg, uint32_t total_length) {
  LogBinaryMessage *message = (LogBinaryMessage *)msg;
  time_t timestamp;
  struct pbl_tm tm;

  if (s_dump_sh == nullptr) {
    return false;
  }

  // Messages hold the low 32 bits of the time
  timestamp =
      pbl_time_from_time32((pbl_time32_t)pbl_be32_to_cpu(message->timestamp), pbl_realtime());
  pbl_gmtime_r(&timestamp, &tm);

  message->message[message->message_length] = 0;
  pbl_shell_print(s_dump_sh, "%c %04d-%02d-%02d %02d:%02d:%02d %s:%d> %s",
                  pbl_log_get_level_char(message->log_level), tm.tm_year + 1900, tm.tm_mon + 1,
                  tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, message->filename,
                  (int)pbl_cpu_to_be16(message->line_number), message->message);
  return true;
}

static void prv_dump_completed_cb(bool success) {
  const struct pbl_shell *sh = s_dump_sh;

  if (sh == nullptr) {
    return;
  }

  s_dump_sh = nullptr;
  pbl_shell_cmd_done(sh, success ? 0 : -EIO);
}

static int prv_dump(const struct pbl_shell *sh, int generation) {
  // Completion runs later on this same task, or synchronously (with s_dump_sh still unset) when
  // the generation doesn't exist.
  if (!pbl_log_flash_dump(generation, prv_dump_line_cb, prv_dump_completed_cb)) {
    pbl_shell_error(sh, "log generation %d not found", generation);
    return -ENOENT;
  }

  s_dump_sh = sh;
  return -EINPROGRESS;
}

static int prv_cmd_dump_current(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_dump(sh, 0);
}

static int prv_cmd_dump_last(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_dump(sh, 1);
}

static int prv_cmd_dump_gen(const struct pbl_shell *sh, size_t argc, char **argv) {
  long generation;

  if (pbl_shell_strtol(argv[1], &generation) != 0 || generation < 0) {
    pbl_shell_error(sh, "invalid generation '%s'", argv[1]);
    return -EINVAL;
  }

  return prv_dump(sh, generation);
}

static void prv_spam_cb(void *data) {
  uint32_t iteration = (uintptr_t)data;
  uint8_t buffer[128];
  time_t base = pbl_realtime();

  for (int i = 0; i < 16; ++i) {
    LogBinaryMessage *msg = (LogBinaryMessage *)buffer;
    msg->timestamp = pbl_cpu_to_be32(base + iteration * 16 + i);
    msg->log_level = LOG_LEVEL_ERROR;
    msg->message_length = sizeof(buffer) - sizeof(LogBinaryMessage);
    msg->line_number = 0;
    strncpy(msg->filename, "spam.exe", sizeof(msg->filename));
    char letter = 'A' + i;
    memset(msg->message, letter, msg->message_length - 1);
    msg->message[msg->message_length - 1] = 0;

    uint32_t flash_addr = pbl_log__flash_storage_log_start(sizeof(buffer));
    pbl_log__flash_storage_write(buffer, flash_addr, sizeof(buffer));
  }
}

static int prv_cmd_spam(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_shell_print(sh, "spam logs!");
  for (int i = 0; i < 16; ++i) {
    pbl_sys_work_call(prv_spam_cb, (void *)(uintptr_t)i);
  }
  return 0;
}

static const struct pbl_shell_cmd sub_log_dump[] = {
  PBL_SHELL_CMD(current, nullptr, "Dump the current boot log", prv_cmd_dump_current),
  PBL_SHELL_CMD(last, nullptr, "Dump the previous boot log", prv_cmd_dump_last),
  PBL_SHELL_CMD_ARG(gen, nullptr, "Dump a boot log generation <n>", prv_cmd_dump_gen, 2, 0),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_SUBCMD_ADD(sub_log, dump, sub_log_dump, "Dump flash logs", nullptr, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_log, spam, nullptr, "Fill the flash log with junk", prv_cmd_spam, 0, 0);

#endif
