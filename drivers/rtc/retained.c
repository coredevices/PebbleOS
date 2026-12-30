/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/drivers/nvmem.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/drivers/rtc/retained.h>
#include <pbl/kernel/time.h>

// The time last set, and the uptime when it was: a reset restarts the uptime, so the time
// resumes from the last value set.
static uint64_t s_set_uptime_ms;

static int prv_get_time(const struct pbl_rtc *rtc, time_t *t) {
  uint32_t set_time[2];
  int ret;

  ret = pbl_nvmem_device_read(RETAINED, CONFIG_RTC_RETAINED_OFFSET, sizeof(set_time[0]),
                              &set_time[0]);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_nvmem_device_read(RETAINED, CONFIG_RTC_RETAINED_HI_OFFSET, sizeof(set_time[1]),
                              &set_time[1]);
  if (ret != 0) {
    return ret;
  }

  *t = (time_t)(((uint64_t)set_time[1] << 32) | set_time[0]) +
       (time_t)((pbl_uptime_ms() - s_set_uptime_ms) / 1000U);

  return 0;
}

static int prv_set_time(const struct pbl_rtc *rtc, time_t t) {
  const uint32_t set_time[2] = {(uint32_t)t, (uint32_t)((uint64_t)t >> 32)};
  int ret;

  ret = pbl_nvmem_device_write(RETAINED, CONFIG_RTC_RETAINED_OFFSET, sizeof(set_time[0]),
                               &set_time[0]);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_nvmem_device_write(RETAINED, CONFIG_RTC_RETAINED_HI_OFFSET, sizeof(set_time[1]),
                               &set_time[1]);
  if (ret != 0) {
    return ret;
  }

  s_set_uptime_ms = pbl_uptime_ms();

  return 0;
}

// The time is kept in 64 bits.
static void prv_get_range(const struct pbl_rtc *rtc, time_t *min, time_t *max) {
  *min = 0;
  *max = INT64_MAX;
}

static const struct pbl_rtc_ops s_ops = {
  .get_time = prv_get_time,
  .set_time = prv_set_time,
  .get_range = prv_get_range,
};

PBL_DEVICE_STATE_DEFINE(pbl_rtc_retained);
const struct pbl_rtc pbl_rtc_retained =
    PBL_RTC_INIT(pbl_rtc_retained, "rtc", nullptr, nullptr, &s_ops);
PBL_DEVICE_REGISTER(pbl_rtc_retained, &pbl_rtc_retained.dev);
