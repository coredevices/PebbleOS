/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/time.h>

#include <pebble/services/time.h>
#include <pebble/syscall/syscall.h>
#include <services/clock/tz_storage.h>

// Fakes the clock service's timezone storage and its time syscalls, over
// fake_rtc.c.

static TimezoneInfo s_tzinfo;

time_t sys_get_time(void) {
  return pbl_realtime();
}

uint64_t sys_get_ticks(void) {
  return pbl_uptime_ticks();
}

void tz_storage_save(const TimezoneInfo *tz_info) {
  s_tzinfo = *tz_info;
}

void tz_storage_load(TimezoneInfo *tz_info) {
  *tz_info = s_tzinfo;
}

bool tz_storage_is_set(void) {
  return memcmp(s_tzinfo.tm_zone, "\0\0\0\0", 4) != 0;
}

void tz_storage_clear(void) {
  memset(&s_tzinfo, 0, sizeof(s_tzinfo));
}
