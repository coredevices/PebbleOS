/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>
#include <time.h>

/**
 * @defgroup util_time Calendar time
 * @ingroup util
 * @brief Calendar arithmetic independent of the time zone and the RTC.
 * @{
 */

/** @brief Size of @c tm_zone in struct pbl_tm, including the terminating NUL. */
#define PBL_TZ_LEN 6

/**
 * structure containing broken-down time for expressing calendar time
 * (ie. Year, Month, Day of Month, Hour of Day) and timezone information
 */
struct pbl_tm {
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
  char tm_zone[PBL_TZ_LEN]; /*!< Timezone abbreviation */
};

/**
 * @brief Seconds since the epoch, as a 32-bit @c time_t holds them.
 *
 * For interfaces that keep a 32-bit @c time_t whatever the width of the native one.
 */
typedef int32_t pbl_time32_t;

/** @brief Year that @c tm_year in struct pbl_tm counts from. */
#define PBL_TM_YEAR_ORIGIN 1900
/** @brief Year of the Unix epoch. */
#define PBL_EPOCH_YEAR 1970
/** @brief Day of the week of the Unix epoch (Thursday), as an enum pbl_weekday value. */
#define PBL_EPOCH_WDAY 4

/** @brief Day of the week, numbered like @c tm_wday. */
enum pbl_weekday {
  /** Sunday. */
  PBL_SUNDAY = 0,
  /** Monday. */
  PBL_MONDAY,
  /** Tuesday. */
  PBL_TUESDAY,
  /** Wednesday. */
  PBL_WEDNESDAY,
  /** Thursday. */
  PBL_THURSDAY,
  /** Friday. */
  PBL_FRIDAY,
  /** Saturday. */
  PBL_SATURDAY,
};

/**
 * @brief Check whether a day is a working day (Monday to Friday).
 *
 * @param day Day of the week.
 * @return true for Monday to Friday.
 */
static inline bool pbl_time_is_weekday(enum pbl_weekday day) {
  return (day >= PBL_MONDAY) && (day <= PBL_FRIDAY);
}

/**
 * @brief Check whether a day is on the weekend (Saturday or Sunday).
 *
 * @param day Day of the week.
 * @return true for Saturday and Sunday.
 */
static inline bool pbl_time_is_weekend(enum pbl_weekday day) {
  return (day == PBL_SATURDAY) || (day == PBL_SUNDAY);
}

/**
 * @brief Check whether a Gregorian year is a leap year.
 *
 * @param year Full year, e.g. 2024.
 * @return true for a leap year.
 */
bool pbl_time_is_leap_year(int year);

/**
 * @brief Get the number of days in a month.
 *
 * @param month Month of the year, 1 (January) to 12 (December).
 * @param is_leap_year Whether the year is a leap year.
 * @return Number of days, 28 to 31.
 */
int pbl_time_days_in_month(int month, bool is_leap_year);

/**
 * @brief Split a duration into days, hours, minutes and seconds.
 *
 * @param seconds Duration in seconds.
 * @param[out] days Whole days.
 * @param[out] hours Remaining hours, 0 to 23.
 * @param[out] minutes Remaining minutes, 0 to 59.
 * @param[out] secs Remaining seconds, 0 to 59.
 */
void pbl_time_split_seconds(uint32_t seconds, uint32_t *days, uint32_t *hours, uint32_t *minutes,
                            uint32_t *secs);

/**
 * @brief Convert an hour of the day to the hour shown on a clock.
 *
 * @param hour Hour of the day, 0 to 23.
 * @param is_24h Whether the clock uses the 24-hour format.
 * @return @p hour on a 24-hour clock, or 1 to 12 on a 12-hour clock.
 */
int pbl_time_display_hour(int hour, bool is_24h);

/**
 * @brief Add a delta to a minute of the day, wrapping around midnight.
 *
 * @param minute Minute of the day, 0 to 1439.
 * @param delta Minutes to add, at most one day in either direction.
 * @return Adjusted minute of the day, 0 to 1439.
 */
int pbl_time_minute_of_day_adjust(int minute, int delta);

/**
 * @brief Fill the calendar fields of a struct pbl_tm from seconds since the epoch.
 *
 * Sets @c tm_sec to @c tm_yday. The DST, offset and zone fields are left untouched.
 *
 * @param t Seconds since the Unix epoch.
 * @param[out] tm Broken-down time.
 */
void pbl_time_breakdown(time_t t, struct pbl_tm *tm);

/**
 * @brief Convert seconds since the epoch to broken-down UTC time.
 *
 * @param timep Seconds since the Unix epoch.
 * @param[out] result Broken-down time, in the UTC zone.
 * @return @p result.
 */
struct pbl_tm *pbl_gmtime_r(const time_t *timep, struct pbl_tm *result);

/**
 * @brief Convert broken-down time to seconds since the epoch.
 *
 * Fields out of their range are carried over, and @c tm_gmtoff is subtracted from the result.
 *
 * @param[in,out] tb Broken-down time, replaced by the UTC broken-down time of the result.
 * @return Seconds since the Unix epoch, or -1 if out of range.
 */
time_t pbl_mktime(struct pbl_tm *tb);

/**
 * @brief Narrow a time to 32 bits.
 *
 * Keeps the low 32 bits, so times past 2038 wrap like a 32-bit @c time_t does.
 *
 * @param t Seconds since the Unix epoch.
 * @return @p t as a 32-bit time.
 */
static inline pbl_time32_t pbl_time_to_time32(time_t t) {
  return (pbl_time32_t)(uint32_t)t;
}

/**
 * @brief Widen a 32-bit time.
 *
 * Up to 2038 (while @p reference fits in 32 bits) this is a plain sign extension. Later, the
 * result is the time closest to @p reference with the same low 32 bits, so recent times keep
 * their meaning after they wrap.
 *
 * @param t 32-bit time.
 * @param reference Current time, to place @p t relative to.
 * @return @p t as seconds since the Unix epoch.
 */
time_t pbl_time_from_time32(pbl_time32_t t, time_t reference);

/**
 * @brief Widen the low 32 bits of a time known to be near @p reference.
 *
 * The result is the time closest to @p reference with the same low 32 bits, before 2038 too, so
 * a near future time past 2038 is not sign extended into 1901. Use it for times the firmware
 * knows are within 68 years of now, unlike pbl_time_from_time32(), which keeps how a 32-bit
 * @c time_t from an app read before 2038.
 *
 * A time exactly 2^31 s away either way resolves to the past. 0 is not special: with
 * @p reference past 2038 it maps to 2106, so callers that use 0 as "unset" must check it first.
 *
 * @param t Low 32 bits of the time.
 * @param reference Current time, to place @p t relative to.
 * @return @p t as seconds since the Unix epoch.
 */
time_t pbl_time_from_low32(uint32_t t, time_t reference);

/** @} */
