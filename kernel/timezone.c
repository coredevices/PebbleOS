/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/timezone.h>
#include <pbl/util/units.h>

static struct pbl_tz s_tz = {
  .dst_offset = PBL_SEC_PER_HOUR,
};

void pbl_tz_set(const struct pbl_tz *tz) {
  s_tz = *tz;
  s_tz.std_abbr[PBL_TZ_LEN - 1] = '\0';
  s_tz.dst_abbr[PBL_TZ_LEN - 1] = '\0';
}

int32_t pbl_tz_gmtoff(void) {
  return s_tz.gmtoff;
}

int32_t pbl_tz_dst_offset(void) {
  return s_tz.dst_offset;
}

time_t pbl_tz_dst_start(void) {
  return s_tz.dst_start;
}

bool pbl_tz_is_dst(time_t utc_time) {
  if ((s_tz.dst_start == 0) || (s_tz.dst_end == 0)) {
    return false;
  }

  return ((s_tz.dst_start <= utc_time) && (utc_time < s_tz.dst_end)) ||
         ((s_tz.prev_dst_start <= utc_time) && (utc_time < s_tz.prev_dst_end));
}

void pbl_tz_abbr(char *buf, time_t utc_time) {
  (void)strncpy(buf, pbl_tz_is_dst(utc_time) ? s_tz.dst_abbr : s_tz.std_abbr, PBL_TZ_LEN);
  buf[PBL_TZ_LEN - 1] = '\0';
}

time_t pbl_tz_utc_to_local(time_t utc_time) {
  return utc_time + s_tz.gmtoff + (pbl_tz_is_dst(utc_time) ? s_tz.dst_offset : 0);
}

time_t pbl_tz_local_to_utc(time_t local_time) {
  local_time -= s_tz.gmtoff;
  local_time -= pbl_tz_is_dst(local_time - s_tz.dst_offset) ? s_tz.dst_offset : 0;
  return local_time;
}

struct pbl_tm *pbl_localtime_r(const time_t *timep, struct pbl_tm *result) {
  const time_t utc_time = *timep;

  result->tm_isdst = pbl_tz_is_dst(utc_time);
  result->tm_gmtoff = s_tz.gmtoff + (result->tm_isdst ? s_tz.dst_offset : 0);
  pbl_tz_abbr(result->tm_zone, utc_time);
  pbl_time_breakdown(utc_time + result->tm_gmtoff, result);
  return result;
}
