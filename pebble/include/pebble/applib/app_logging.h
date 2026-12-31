/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

/*!
  @file app_logging.h
  @brief Interface for the SDK's App Logging API.
*/

#pragma once

#include <stdint.h>

#include <pbl/kernel/compiler.h>
#include <pbl/util/uuid.h>

#include <logging/logging_private.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup Logging Logging
//!   \brief Functions related to logging from apps.
//!
//! This module contains the functions necessary to log messages through
//! Bluetooth.
//! @note It is no longer necessary to enable app logging output from the "settings->about" menu on
//! the Pebble for them to be transmitted!  Instead use the "pebble logs" command included with the
//! SDK to activate logs.  The logs will appear right in your console. Logging over Bluetooth is a
//! fairly power hungry operation that non-developers will not need when your apps are distributed.
//!   @{

// @internal
// Log an app message, takes a va_list rather than varags
// @see app_log
void app_log_vargs(uint8_t log_level, const char *src_filename, int src_line_number,
                   const char *fmt, va_list args);

//! The number of bytes of the source file's basename that \ref app_log keeps,
//! without the terminating NUL byte. Future firmware versions may change it.
#define APP_LOG_FILE_NAME_MAX_LENGTH 15

//! The number of bytes of the formatted message that \ref app_log keeps, without
//! the terminating NUL byte. Future firmware versions may change it.
#define APP_LOG_MESSAGE_MAX_LENGTH 87

//! Log an app message.
//!
//! The current firmware keeps the last 15 bytes of the source file's basename and
//! the first 87 bytes of the formatted message. These limits exclude the terminating
//! NUL bytes and may change in future firmware versions.
//!
//! Log messages are text. Both `%s` and `%.*s` stop reading the string argument at
//! the first NUL byte. In `"%.*s", length, str`, the precision sets a maximum byte
//! count. Encode binary data as text before logging it.
//!
//! @param log_level The severity of the message (see \ref AppLogLevel)
//! @param src_filename The source file where the log originates from
//! @param src_line_number The line number in the source file where the log originates from
//! @param fmt A C formatting string
//! @param ... The arguments for the formatting string
//! \sa snprintf for details about the C formatting string.
#if __clang__
void app_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...);
#else
void app_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt, ...)
    PBL_FORMAT_PRINTF(4, 5);
#endif

//! Calls app_log() with the current file name and line number. The same length
//! limits and string formatting rules apply.
//! @param level The log level to log output as
//! @param fmt A C formatting string
//! @param args The arguments for the formatting string
#define APP_LOG(level, fmt, args...) app_log(level, __FILE_NAME__, __LINE__, fmt, ##args)

//! Suggested log level values
typedef enum {
  //! Error level log message
  APP_LOG_LEVEL_ERROR = 1,
  //! Warning level log message
  APP_LOG_LEVEL_WARNING = 50,
  //! Info level log message
  APP_LOG_LEVEL_INFO = 100,
  //! Debug level log message
  APP_LOG_LEVEL_DEBUG = 200,
  //! Verbose Debug level log message
  APP_LOG_LEVEL_DEBUG_VERBOSE = 255,
} AppLogLevel;

//!   @}
//! @}

// @internal
// Returns true if app logging over Bluetooth is enabled (someone is listening)
bool app_log_is_bt_enabled(void);

typedef struct PBL_PACKED AppLogBinaryMessage {
  Uuid uuid;
  LogBinaryMessage log_msg;
} AppLogBinaryMessage;
