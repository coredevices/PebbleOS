/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include <pbl/util/time.h>

/**
 * @defgroup kernel_timezone Time zone
 * @ingroup kernel
 * @brief The system time zone, and conversions between UTC and local time.
 *
 * The kernel keeps one time zone for the whole system: its offset from UTC, its abbreviations
 * and up to two daylight saving time (DST) periods, the current or next one and the one before
 * it. Whoever knows the time zone sets it with pbl_tz_set(); until then, local time is UTC.
 *
 * @code{.c}
 * time_t now = pbl_realtime();
 * struct pbl_tm tm;
 * pbl_localtime_r(&now, &tm);
 * @endcode
 * @{
 */

/** @brief Time zone. */
struct pbl_tz {
  /** Abbreviation outside DST, NUL terminated. */
  char std_abbr[PBL_TZ_LEN];
  /** Abbreviation during DST, NUL terminated. */
  char dst_abbr[PBL_TZ_LEN];
  /** Offset from UTC outside DST, in seconds. */
  int32_t gmtoff;
  /** Offset added to @c gmtoff during DST, in seconds. */
  int32_t dst_offset;
  /** UTC start of the current or next DST period, 0 if none. */
  time_t dst_start;
  /** UTC end of the current or next DST period, 0 if none. */
  time_t dst_end;
  /** UTC start of the DST period before @c dst_start, 0 if none. */
  time_t prev_dst_start;
  /** UTC end of the DST period before @c dst_start, 0 if none. */
  time_t prev_dst_end;
};

/**
 * @brief Set the system time zone.
 *
 * @param tz New time zone.
 */
void pbl_tz_set(const struct pbl_tz *tz);

/**
 * @brief Get the offset of the time zone from UTC, without DST.
 *
 * @return Offset in seconds.
 */
int32_t pbl_tz_gmtoff(void);

/**
 * @brief Get the offset added during DST.
 *
 * @return Offset in seconds.
 */
int32_t pbl_tz_dst_offset(void);

/**
 * @brief Get the start of the current or next DST period.
 *
 * @return UTC time, 0 if none.
 */
time_t pbl_tz_dst_start(void);

/**
 * @brief Check whether DST applies at a given time.
 *
 * @param utc_time UTC time.
 * @return true if @p utc_time falls within a DST period.
 */
bool pbl_tz_is_dst(time_t utc_time);

/**
 * @brief Get the time zone abbreviation in effect at a given time.
 *
 * @param[out] buf Buffer of @c PBL_TZ_LEN bytes, receives a NUL terminated abbreviation.
 * @param utc_time UTC time, deciding whether DST applies.
 */
void pbl_tz_abbr(char *buf, time_t utc_time);

/**
 * @brief Convert UTC time to local time.
 *
 * @param utc_time UTC time.
 * @return Local time.
 */
time_t pbl_tz_utc_to_local(time_t utc_time);

/**
 * @brief Convert local time to UTC time.
 *
 * Ambiguous during the hour repeated when DST ends.
 *
 * @param local_time Local time.
 * @return UTC time.
 */
time_t pbl_tz_local_to_utc(time_t local_time);

/**
 * @brief Convert seconds since the epoch to broken-down local time.
 *
 * @param timep Seconds since the Unix epoch.
 * @param[out] result Broken-down time, in the system time zone.
 * @return @p result.
 */
struct pbl_tm *pbl_localtime_r(const time_t *timep, struct pbl_tm *result);

/** @} */
