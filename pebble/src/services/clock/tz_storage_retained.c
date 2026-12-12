/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "tz_storage.h"

#include <stdint.h>
#include <string.h>

#include <pbl/drivers/nvmem.h>

#define TZ_WORDS 5U

static_assert(sizeof(TimezoneInfo) <= TZ_WORDS * sizeof(uint32_t),
              "TimezoneInfo must fit in the timezone words");

void tz_storage_save(const TimezoneInfo *tz_info) {
  uint32_t raw[TZ_WORDS] = {};

  memcpy(raw, tz_info, sizeof(*tz_info));
  (void)pbl_nvmem_device_write(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_OFFSET,
                               sizeof(raw), raw);
}

void tz_storage_load(TimezoneInfo *tz_info) {
  uint32_t raw[TZ_WORDS] = {};

  (void)pbl_nvmem_device_read(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_OFFSET,
                              sizeof(raw), raw);
  memcpy(tz_info, raw, sizeof(*tz_info));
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

  (void)pbl_nvmem_device_write(RETAINED, CONFIG_SERVICE_CLOCK_TZ_STORAGE_RETAINED_OFFSET,
                               sizeof(raw), raw);
}
