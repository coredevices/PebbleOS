/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <pebble/api/base.h>

//! @addtogroup Foundation
//! @{

//! @addtogroup WallTime Wall Time
//! @brief Functions, data structures and other things related to wall clock time.
//!
//! This module contains utilities to get the current time and create strings with formatted
//! dates and times.
//! @{

/** @brief Weekday values */
typedef enum {
  /** Today */
  TODAY = 0,
  /** Sunday */
  SUNDAY,
  /** Monday */
  MONDAY,
  /** Tuesday */
  TUESDAY,
  /** Wednesday */
  WEDNESDAY,
  /** Thursday */
  THURSDAY,
  /** Friday */
  FRIDAY,
  /** Saturday */
  SATURDAY,
} WeekDay;

/**
 * @brief Copies a time string into the buffer, formatted according to the user's time display
 * preferences (such as 12h/24h time).
 *
 * Example results: "7:30" or "15:00".
 * @note AM/PM are also outputted with the time if the user's preference is 12h time.
 * @param[out] buffer A pointer to the buffer to copy the time string into
 * @param size The maximum size of buffer
 */
void clock_copy_time_string(char *buffer, uint8_t size);

/**
 * @brief Gets the user's 12/24h clock style preference.
 * @return `true` if the user prefers 24h-style time display or `false` if the
 * user prefers 12h-style time display.
 */
bool clock_is_24h_style(void);

/**
 * @brief Converts a (day, hour, minute) specification to a UTC timestamp occurring in the future.
 *
 * Always returns a timestamp for the next occurring instance,
 * example: specifying TODAY@14:30 when it is 14:40 will return a timestamp for tomorrow at
 * 14:30, while specifying the current day of the week will return a timestamp for 7 days from
 * now.
 * @param day WeekDay day of week including support for specifying TODAY
 * @param hour hour specified in 24-hour format [0-23]
 * @param minute minute [0-59]
 * @return UTC timestamp of the next occurrence.
 */
time_t clock_to_timestamp(WeekDay day, int hour, int minute)
    PBL_SDK_SYMBOL(clock_to_timestamp, 121);

/**
 * @brief Checks if timezone is currently set, otherwise gmtime == localtime.
 * @return `true` if timezone has been set, false otherwise
 */
bool clock_is_timezone_set(void);

#if defined(PBL_SDK_HEADERS)

//! The maximum length for a timezone full name (e.g. America/Chicago)
#define TIMEZONE_NAME_LENGTH 32

//! If timezone is set, copies the current timezone long name (e.g. America/Chicago)
//! to user-provided buffer.
//! @param timezone A pointer to the buffer to copy the timezone long name into
//! @param buffer_size Size of the allocated buffer to copy the timezone long name into
//! @note timezone buffer should be at least TIMEZONE_NAME_LENGTH bytes
void clock_get_timezone(char *timezone, size_t buffer_size);

#endif // PBL_SDK_HEADERS

//! @} // group WallTime

//! @} // group Foundation
