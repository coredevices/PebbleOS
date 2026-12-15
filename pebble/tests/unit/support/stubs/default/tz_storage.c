/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/kernel/compiler.h>

#include <pebble/services/time.h>
#include <services/clock/rtc_sync.h>
#include <services/clock/tz_storage.h>

PBL_WEAK void tz_storage_save(const TimezoneInfo *tz_info) {
}

PBL_WEAK void tz_storage_load(TimezoneInfo *tz_info) {
}

PBL_WEAK bool tz_storage_is_set(void) {
  return false;
}

PBL_WEAK void tz_storage_clear(void) {
}

PBL_WEAK void rtc_sync_save(void) {
}

PBL_WEAK void rtc_sync_start(void) {
}

PBL_WEAK void rtc_sync_get_range(time_t *min, time_t *max) {
  *min = 0;
  *max = INT64_MAX;
}
