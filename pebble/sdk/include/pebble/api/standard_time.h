/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <pebble/api/base.h>

//! @addtogroup StandardC Standard C
//! @{

//! @addtogroup StandardTime Time
//! \brief Standard system time functions
//!
//! This module contains standard time functions and formatters for printing.
//! Note that Pebble now supports both local time and UTC time
//! (including timezones and daylight savings time).
//! Most of these functions are part of the C standard library which is documented at
//! https://sourceware.org/newlib/libc.html#Timefns
//! @{

#if defined(PBL_SDK_HEADERS)

//! @brief Size of @c tm_zone in struct tm, including the terminating NUL.
#define TZ_LEN 6

#endif // PBL_SDK_HEADERS

#define SECONDS_PER_MINUTE (60)

#define MINUTES_PER_HOUR (60)

#define SECONDS_PER_HOUR (SECONDS_PER_MINUTE * MINUTES_PER_HOUR)

#define HOURS_PER_DAY (24)

#define MINUTES_PER_DAY (HOURS_PER_DAY * MINUTES_PER_HOUR)

#define SECONDS_PER_DAY (MINUTES_PER_DAY * SECONDS_PER_MINUTE)

#if defined(PBL_SDK_HEADERS)

/**
 * structure containing broken-down time for expressing calendar time
 * (ie. Year, Month, Day of Month, Hour of Day) and timezone information
 */
struct tm {
  int tm_sec;   /*!< Seconds. [0-60] (1 leap second) */
  int tm_min;   /*!< Minutes. [0-59] */
  int tm_hour;  /*!< Hours.  [0-23] */
  int tm_mday;  /*!< Day. [1-31] */
  int tm_mon;   /*!< Month. [0-11] */
  int tm_year;  /*!< Years since 1900 */
  int tm_wday;  /*!< Day of week. [0-6] */
  int tm_yday;  /*!< Days in year.[0-365] */
  int tm_isdst; /*!< DST. [-1/0/1] */

  int tm_gmtoff; /*!< Total seconds east of UTC, DST included. tm_isdst is an indicator only --
                      never add it to this value. */
  char tm_zone[TZ_LEN]; /*!< Timezone abbreviation */
};

//! Format the time value at tm according to fmt and place the result in a buffer s of size max
//! @param s A preallocation char array of size max
//! @param maxsize the size of the array s
//! @param format a formatting string
//! @param tm_p A pointer to a struct tm containing a broken out time value
//! @return The number of bytes placed in the array s, not including the null byte,
//!   0 if the value does not fit.
size_t strftime(char *s, size_t maxsize, const char *format, const struct tm *tm_p);

//! convert the time value pointed at by clock to a struct tm which contains the time
//! adjusted for the local timezone
//! @param timep A pointer to an object of type time_t that contains a time value
//! @return A pointer to a struct tm containing the broken out time value adjusted
//!   for the local timezone
struct tm *localtime(const time_t *timep) PBL_SDK_SYMBOL(localtime, 121);

//! convert the time value pointed at by clock to a struct tm
//!   which contains the time expressed in Coordinated Universal Time (UTC)
//! @param timep A pointer to an object of type time_t that contains a time value
//! @return A pointer to a struct tm containing Coordinated Universal Time (UTC)
struct tm *gmtime(const time_t *timep) PBL_SDK_SYMBOL(gmtime, 121);

//! convert the broken-down time structure to a timestamp
//!   expressed in Coordinated Universal Time (UTC)
//! @param tb A pointer to an object of type tm that contains broken-down time
//! @return The number of seconds since epoch, January 1st 1970
time_t mktime(struct tm *tb) PBL_SDK_SYMBOL(mktime, 121);

//! Obtain the number of seconds since epoch.
//! Note that the epoch is not adjusted for Timezones and Daylight Savings.
//! @param tloc Optionally points to an address of a time_t variable to store the time in.
//!     If you only want to use the return value, you may pass NULL into tloc instead
//! @return The number of seconds since epoch, January 1st 1970
time_t time(time_t *tloc) PBL_SDK_SYMBOL(time, 121);

//! Obtain the number of seconds elapsed between beginning and end represented as a double.
//! @param end A time_t variable representing some number of seconds since epoch, January 1st 1970
//! @param beginning A time_t variable representing some number of seconds since epoch,
//!     January 1st 1970. Note that end should be greater than beginning, but this is not enforced.
//! @return The number of seconds elapsed between beginning and end.
//! @note Pebble uses software floating point emulation.  Including this function which returns a
//!     double will significantly increase the size of your binary.  We recommend directly
//!     subtracting both timestamps to calculate a time difference.
//!     \code{.c}
//!     int difference = ts1 - ts2;
//!     \endcode
double difftime(time_t end, time_t beginning) PBL_SDK_SYMBOL(difftime, 121);

#endif // PBL_SDK_HEADERS

//! Obtain the number of seconds and milliseconds part since the epoch.
//!   This is a non-standard C function provided for convenience.
//! @param tloc if provided receives the current UTC Unix Time seconds portion
//! @param out_ms if provided receives the current Unix Time milliseconds portion
//! @return Current Unix Time milliseconds portion
uint16_t time_ms(time_t *tloc, uint16_t *out_ms) PBL_SDK_SYMBOL(time_ms, 121);

#if defined(PBL_SDK_HEADERS)

time_t time_start_of_today(void) PBL_SDK_SYMBOL(time_start_of_today, 121);

#endif // PBL_SDK_HEADERS

//! @} // group StandardTime

//! @} // group StandardC
