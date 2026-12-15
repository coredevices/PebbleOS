/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/timezone.h>
#include <pbl/kernel/types.h>
#include <pbl/util/time.h>
#include <pbl/util/units.h>

#include <pebble/services/time.h>
#include <pebble/syscalls.h>

PBL_SYSCALL(time_t, sys_time_utc_to_local, (VAL, time_t, t)) {
  return pbl_tz_utc_to_local(t);
}

// P*T is PDT during DST and PST outside it. B*T is the UK's BST in summer and GMT in winter.
static void prv_abbr(char *out, const TimezoneInfo *tz_info, bool dst) {
  memcpy(out, tz_info->tm_zone, sizeof(tz_info->tm_zone));
  out[PBL_TZ_LEN - 1] = '\0';

  char *dst_char = strchr(out, '*');
  if (!dst_char) {
    return;
  }
  *dst_char = dst ? 'D' : 'S';
  if (!strcmp(out, "BDT")) {
    strcpy(out, "BST");
  } else if (!strcmp(out, "BST")) {
    strcpy(out, "GMT");
  }
}

void time_util_update_timezone(const TimezoneInfo *tz_info, time_t prev_dst_start,
                               time_t prev_dst_end) {
  struct pbl_tz tz = {
    .gmtoff = tz_info->tm_gmtoff,
    // Lord Howe Island has a half-hour DST
    .dst_offset = (tz_info->dst_id == DSTID_LORDHOWE) ? PBL_SEC_PER_HOUR / 2 : PBL_SEC_PER_HOUR,
    .dst_start = tz_info->dst_start,
    .dst_end = tz_info->dst_end,
    .prev_dst_start = prev_dst_start,
    .prev_dst_end = prev_dst_end,
  };

  prv_abbr(tz.std_abbr, tz_info, false);
  prv_abbr(tz.dst_abbr, tz_info, true);
  pbl_tz_set(&tz);
}

time_t time_util_get_midnight_of(time_t ts) {
  struct pbl_tm tm;
  pbl_localtime_r(&ts, &tm);
  tm.tm_hour = 0;
  tm.tm_min = 0;
  tm.tm_sec = 0;
  return pbl_mktime(&tm);
}

bool time_util_range_spans_day(time_t start, time_t end, time_t start_of_day) {
  return (start <= start_of_day && end >= (start_of_day + PBL_SEC_PER_DAY));
}

time_t time_util_utc_to_local_offset(void) {
  time_t now = pbl_realtime();
  return (pbl_tz_utc_to_local(now) - now);
}

// ---------------------------------------------------------------------------------------
enum pbl_weekday time_util_get_day_in_week(time_t utc_sec) {
  struct pbl_tm local_tm;
  pbl_localtime_r(&utc_sec, &local_tm);
  return local_tm.tm_wday;
}

// ---------------------------------------------------------------------------------------
uint32_t time_util_get_day(time_t utc_sec) {
  // Convert to local seconds
  time_t local_sec = pbl_tz_utc_to_local(utc_sec);

  // Figure out the day index
  return (local_sec / PBL_SEC_PER_DAY);
}

// ---------------------------------------------------------------------------------------
int time_util_get_minute_of_day(time_t utc_sec) {
  struct pbl_tm local_tm;
  pbl_localtime_r(&utc_sec, &local_tm);
  return (local_tm.tm_hour * PBL_MIN_PER_HOUR) + local_tm.tm_min;
}

// ---------------------------------------------------------------------------------------
time_t time_start_of_today(void) {
  time_t now = pbl_realtime();
  return time_util_get_midnight_of(now);
}

PBL_SYSCALL(time_t, sys_time_start_of_today) {
  return time_start_of_today();
}

// ---------------------------------------------------------------------------------------
uint32_t time_get_uptime_seconds(void) {
  uint64_t ticks = pbl_uptime_ticks();
  return ticks / PBL_TICK_HZ;
}
