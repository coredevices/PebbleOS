/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/debug.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sched.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/log_hashing.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/core_id.h>
#include <pbl/util/string.h>

#include <logging/logging_private.h>

#define NEW_LOG_HEADER "NL" NEW_LOG_VERSION
static_assert((PBL_CORE_ID_MAIN_MCU & PACKED_CORE_MASK) == PBL_CORE_ID_MAIN_MCU,
              "Core number invalid");
#define str(s)  xstr(s)
#define xstr(s) #s

#ifdef CONFIG_LOG_HASHED
// Define the .log_string section format.
static const char prv_NewLogHeader[] PBL_NOCOMMON PBL_USED PBL_SECTION(".log_string.header") =
    NEW_LOG_HEADER
    "=<file>:<line>:<level>:<color>:<msg>,"
    "CORE_ID=" str(PBL_CORE_ID_MAIN_MCU) ",CORE_NAME=Tintin";

// Confirm the size calculations. If these fail, update tools/loghashing/check_elf_log_strings.py
// We can't currently handle 64 bit values.
static_assert(sizeof(long int) <= 4, "long int larger than expected");
static_assert(sizeof(size_t) <= 4, "size_t larger than expected");
static_assert(sizeof(ptrdiff_t) <= 4, "ptrdiff_t larger than expected");

#endif

static LogState s_state;
static PBL_MUTEX_DEFINE(s_state_mutex);
static bool s_state_mutex_held;

PBL_WEAK LogState *pbl_log__state_get(void) {
  const bool can_block = pbl_kernel_is_running() && !pbl_in_isr() && !pbl_irq_is_locked();

  if (can_block && pbl_mutex_lock(&s_state_mutex, PBL_MSEC(1000)) != 0) {
    return nullptr;
  }

  // Logging while logging, or from where the mutex cannot be taken
  if (s_state.in_progress) {
    if (can_block) {
      pbl_mutex_unlock(&s_state_mutex);
    }
    return nullptr;
  }

  s_state.in_progress = true;
  s_state_mutex_held = can_block;

  return &s_state;
}

PBL_WEAK void pbl_log__state_release(LogState *state) {
  const bool unlock = s_state_mutex_held;

  s_state_mutex_held = false;
  state->in_progress = false;
  if (unlock) {
    pbl_mutex_unlock(&s_state_mutex);
  }
}

PBL_WEAK void pbl_log__submit(LogBinaryMessage *log_message, uint32_t flags) {
  kernel_pbl_log(log_message, flags);
}

PBL_WEAK uint32_t pbl_log__time(void) {
  return (uint32_t)(pbl_realtime_ms() / 1000U);
}

PBL_WEAK uint32_t pbl_log__stack_free(void) {
  return pbl_stack_free();
}

// -------------------------------------------------------------------------------------------
// If we should use a default log message (because stack space is too limited to use sprintf)
// then copy it into 'msg' and return true
static bool prv_use_default_log_msg(LogBinaryMessage *msg, const int max_message_length) {
  // We want to avoid vnsiprintf if we don't have sufficient stack space, so fill in
  //  a default log message
  uint32_t stack_space = pbl_log__stack_free();
  if (stack_space < LOGGING_MIN_STACK_FOR_SPRINTF) {
    strncpy(msg->message, LOGGING_STACK_FULL_MSG, max_message_length);
    msg->message[max_message_length - 1] = 0;
    msg->message_length = strlen(msg->message);
    return true;
  } else {
    return false;
  }
}

// -------------------------------------------------------------------------------------------
static void prv_sprintf_to_msg(LogBinaryMessage *msg, const uint32_t max_message_len,
                               const char *fmt, va_list fmt_args) {
  const size_t avail = max_message_len - msg->message_length;
  if (avail == 0) {
    return;
  }

  // vsnprintf() returns the untruncated length, which can exceed both the
  // buffer and the uint8_t message_length. Only count what was written.
  int written = vsnprintf(msg->message + msg->message_length, avail, fmt, fmt_args);
  if (written < 0) {
    written = 0;
  } else if ((size_t)written >= avail) {
    written = avail - 1;
  }
  msg->message_length += written;
}

// -------------------------------------------------------------------------------------------
int pbl_log_binary_format(char *buffer, int buffer_len, const uint8_t log_level,
                          const char *src_filename_path, int src_line_number, const char *fmt,
                          va_list args) {
  PBL_ASSERTN((unsigned int)buffer_len > sizeof(LogBinaryMessage));

  LogBinaryMessage *msg = (LogBinaryMessage *)buffer;

  msg->timestamp = pbl_cpu_to_be32(pbl_log__time());

  msg->log_level = log_level;
  msg->line_number = pbl_cpu_to_be16(src_line_number & 0xffff);
  msg->message_length = 0;

  // Ensure we only send the last 15 characters of a filename
  const char *filename = PBL_BASENAME(src_filename_path);
  int filename_length = strlen(filename);
  if (filename_length > 15) {
    // If we have to truncate, truncate at the beginning as opposed to the end.
    filename = filename + (filename_length - 15);
  }
  strncpy(msg->filename, filename, sizeof(msg->filename));

  // Copy the log message into the struct and set the message_length param.
  const int max_message_length = buffer_len - sizeof(LogBinaryMessage);

  // Use vnsiprintf only if we don't have sufficient stack space
  if (!prv_use_default_log_msg(msg, max_message_length)) {
    prv_sprintf_to_msg(msg, max_message_length, fmt, args);
  }

  return sizeof(*msg) + msg->message_length;
}

int pbl_log_get_bin_format(char *buffer, int buffer_len, const uint8_t log_level,
                           const char *src_filename_path, int src_line_number, const char *fmt,
                           ...) {
  va_list args;
  va_start(args, fmt);
  int len = pbl_log_binary_format(buffer, buffer_len, log_level, src_filename_path, src_line_number,
                                  fmt, args);
  va_end(args);
  return (len);
}

static void prv_log_internal(uint32_t flags, uint8_t log_level, const char *src_filename,
                             int src_line_number, const char *fmt, va_list args) {
  LogState *state = pbl_log__state_get();
  if (!state) {
    return;
  }

  va_list bin_args;
  va_copy(bin_args, args);

  pbl_log_binary_format(state->buffer, sizeof(state->buffer), log_level, src_filename,
                        src_line_number, fmt, bin_args);
  pbl_log__submit((LogBinaryMessage *)state->buffer, flags);

  va_end(bin_args);
  pbl_log__state_release(state);
}

#ifdef CONFIG_LOG_HASHED

static void prv_log_hashed(uint32_t flags, uint32_t core_number, uint32_t packed_loghash,
                           va_list fmt_args);

void pbl_log_hashed_sync(const uint32_t packed_loghash, ...) {
  va_list fmt_args;
  va_start(fmt_args, packed_loghash);

  prv_log_hashed(0, PBL_CORE_ID_MAIN_MCU, packed_loghash, fmt_args);

  va_end(fmt_args);
}

void pbl_log_hashed_async(const uint32_t packed_loghash, ...) {
  va_list fmt_args;
  va_start(fmt_args, packed_loghash);

  prv_log_hashed(PBL_LOG_FLAG_ASYNC, PBL_CORE_ID_MAIN_MCU, packed_loghash, fmt_args);

  va_end(fmt_args);
}

void pbl_log_hashed_filtered_sync(const uint32_t packed_loghash, ...) {
  va_list fmt_args;
  va_start(fmt_args, packed_loghash);

  prv_log_hashed(PBL_LOG_FLAG_FILTERED, PBL_CORE_ID_MAIN_MCU, packed_loghash, fmt_args);

  va_end(fmt_args);
}

void pbl_log_hashed_filtered_async(const uint32_t packed_loghash, ...) {
  va_list fmt_args;
  va_start(fmt_args, packed_loghash);

  prv_log_hashed(PBL_LOG_FLAG_ASYNC | PBL_LOG_FLAG_FILTERED, PBL_CORE_ID_MAIN_MCU, packed_loghash,
                 fmt_args);

  va_end(fmt_args);
}

// Core Number must be shifted to the correct position.
void pbl_log_hashed_core(const uint32_t core_number, const uint32_t packed_loghash, ...) {
  va_list fmt_args;
  va_start(fmt_args, packed_loghash);

  pbl_log_hashed_vargs(true, core_number, packed_loghash, fmt_args);

  va_end(fmt_args);
}

// Core Number must be shifted to the correct position.
void pbl_log_hashed_vargs(const bool async, const uint32_t core_number,
                          const uint32_t packed_loghash, va_list fmt_args) {
  prv_log_hashed(async ? PBL_LOG_FLAG_ASYNC : 0, core_number, packed_loghash, fmt_args);
}

static void prv_log_hashed(uint32_t flags, uint32_t core_number, uint32_t packed_loghash,
                           va_list fmt_args) {
  LogState *state = pbl_log__state_get();
  if (!state) {
    return;
  }

  unsigned num_fmt_conversions = (packed_loghash >> PACKED_NUM_FMT_OFFSET) & PACKED_NUM_FMT_MASK;
  unsigned str_index_1 = (packed_loghash >> PACKED_STR1FMT_OFFSET) & PACKED_STR1FMT_MASK;
  unsigned str_index_2 = (packed_loghash >> PACKED_STR2FMT_OFFSET) & PACKED_STR2FMT_MASK;
  unsigned level = (packed_loghash >> PACKED_LEVEL_OFFSET) & PACKED_LEVEL_MASK;

  // Add the core number to the hash. This won't matter once we go full binary.
  unsigned hash = ((packed_loghash >> PACKED_HASH_OFFSET) & PACKED_HASH_MASK) | core_number;

  int buffer_len = sizeof(state->buffer);
  char *buffer = state->buffer;

  // Fill in the log message fields
  LogBinaryMessage *msg = (LogBinaryMessage *)buffer;

  msg->timestamp = pbl_cpu_to_be32(pbl_log__time());
  msg->message_length = 0;

  /*
   * The file name and line number are stored in the log_strings section
   * so the waf console displays it.
   */
  msg->line_number = 0;
  msg->filename[0] = '\0';

  /*
   * Unpack the log level
   * Duplicate _VERBOSE -- let's have a reasonable entry for every value should something go
   * wrong on the packing end.
   */
  const uint8_t level_map[8] = {LOG_LEVEL_ALWAYS,        LOG_LEVEL_ERROR,
                                LOG_LEVEL_WARNING,       LOG_LEVEL_INFO,
                                LOG_LEVEL_DEBUG,         LOG_LEVEL_DEBUG_VERBOSE,
                                LOG_LEVEL_DEBUG_VERBOSE, LOG_LEVEL_DEBUG_VERBOSE};
  msg->log_level = level_map[level];

  /*
   * Copy the log message into the struct and set the message_length param.
   * Use a temporary to handle the case
   * where we log over 256 characters and the result of vsniprint
   * won't fit into msg->message_length which is only a uint8_t.
   */
  const int max_message_length = buffer_len - sizeof(LogBinaryMessage);

  // Only use vsnprintf if we have sufficient stack space
  if (!prv_use_default_log_msg(msg, max_message_length)) {
    // add the hashed value for the 'New Log' message
    snprintf(msg->message, max_message_length, "NL:%x", hash);
    msg->message_length += strlen(msg->message);

    if (num_fmt_conversions != 0) {
      char expanded_fmt_buffer[64];
      // Fix the fmt string to include spaces before each % and `` around %s
      memset(expanded_fmt_buffer, 0, sizeof(expanded_fmt_buffer));
      for (unsigned index = 0; index < num_fmt_conversions; ++index) {
        if (((str_index_1 != 0) && ((index + 1) == str_index_1)) ||
            ((str_index_2 != 0) && ((index + 1) == str_index_2))) {
          strcat(expanded_fmt_buffer, " `%s`");
        } else {
          strcat(expanded_fmt_buffer, " %x"); // add a space
        }
      }

      prv_sprintf_to_msg(msg, max_message_length, expanded_fmt_buffer, fmt_args);
    }
  }

  pbl_log__submit((LogBinaryMessage *)state->buffer, flags);
  pbl_log__state_release(state);
}

#endif /* CONFIG_LOG_HASHED */

void pbl_log_vargs(uint8_t log_level, const char *src_filename, int src_line_number,
                   const char *fmt, va_list args) {
  prv_log_internal(PBL_LOG_FLAG_ASYNC, log_level, src_filename, src_line_number, fmt, args);
}

void pbl_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
  va_list args;
  va_start(args, fmt);
  prv_log_internal(PBL_LOG_FLAG_ASYNC, log_level, src_filename, src_line_number, fmt, args);
  va_end(args);
}

void pbl_log_sync(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
                  ...) {
  va_list args;
  va_start(args, fmt);

  prv_log_internal(0, log_level, src_filename, src_line_number, fmt, args);

  va_end(args);
}

void pbl_log_filtered(uint8_t log_level, const char *src_filename, int src_line_number,
                      const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  prv_log_internal(PBL_LOG_FLAG_ASYNC | PBL_LOG_FLAG_FILTERED, log_level, src_filename,
                   src_line_number, fmt, args);
  va_end(args);
}

void pbl_log_filtered_sync(uint8_t log_level, const char *src_filename, int src_line_number,
                           const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  prv_log_internal(PBL_LOG_FLAG_FILTERED, log_level, src_filename, src_line_number, fmt, args);
  va_end(args);
}
