/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "tz_storage.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <pbl/drivers/nvmem.h>

#define TZ_WORDS 5U

// The fields up to tm_gmtoff are stored as raw words, then the low words of the DST times.
#define TZ_RAW_WORDS 3U
static_assert(offsetof(TimezoneInfo, tm_gmtoff) + sizeof(int32_t) ==
                  TZ_RAW_WORDS * sizeof(uint32_t),
              "TimezoneInfo layout changed");

void tz_storage_save(const TimezoneInfo *tz_info) {
  uint32_t raw[TZ_WORDS] = {};

  memcpy(raw, tz_info, TZ_RAW_WORDS * sizeof(uint32_t));
  raw[TZ_RAW_WORDS] = (uint32_t)tz_info->dst_start;
  raw[TZ_RAW_WORDS + 1] = (uint32_t)tz_info->dst_end;
  (void)pbl_nvmem_device_write(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_OFFSET,
                               sizeof(raw), raw);

  const uint32_t hi[2] = {
    (uint32_t)((uint64_t)tz_info->dst_start >> 32),
    (uint32_t)((uint64_t)tz_info->dst_end >> 32),
  };
  (void)pbl_nvmem_device_write(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_DST_HI_OFFSET,
                               sizeof(hi), hi);
}

void tz_storage_load(TimezoneInfo *tz_info) {
  uint32_t raw[TZ_WORDS] = {};
  uint32_t hi[2] = {};

  (void)pbl_nvmem_device_read(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_OFFSET,
                              sizeof(raw), raw);
  (void)pbl_nvmem_device_read(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_DST_HI_OFFSET,
                              sizeof(hi), hi);
  *tz_info = (TimezoneInfo){};
  memcpy(tz_info, raw, TZ_RAW_WORDS * sizeof(uint32_t));
  tz_info->dst_start = (time_t)(((uint64_t)hi[0] << 32) | raw[TZ_RAW_WORDS]);
  tz_info->dst_end = (time_t)(((uint64_t)hi[1] << 32) | raw[TZ_RAW_WORDS + 1]);
}

bool tz_storage_is_set(void) {
  uint32_t abbr_start;

  // Set once an abbreviation, possibly "UNK", is stored.
  return pbl_nvmem_device_read(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_OFFSET,
                               sizeof(abbr_start), &abbr_start) == 0 &&
         abbr_start != 0U;
}

void tz_storage_clear(void) {
  const uint32_t raw[TZ_WORDS] = {};
  const uint32_t hi[2] = {};

  (void)pbl_nvmem_device_write(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_OFFSET,
                               sizeof(raw), raw);
  (void)pbl_nvmem_device_write(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_DST_HI_OFFSET,
                               sizeof(hi), hi);
}
