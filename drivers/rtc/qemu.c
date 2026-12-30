/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/drivers/rtc/qemu.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#define RTC_TIME_LO_OFFSET 0x00U
#define RTC_TIME_HI_OFFSET 0x04U
#define RTC_CTRL_OFFSET    0x0CU

#define RTC_CTRL_ALARM_IE (1U << 0)

static inline uintptr_t prv_base(const struct pbl_rtc *rtc) {
  return PBL_CONTAINER_OF(rtc, const struct pbl_rtc_qemu, rtc)->base;
}

static int prv_get_time(const struct pbl_rtc *rtc, time_t *t) {
  uint32_t hi;
  uint32_t lo;

  // Read the high word on both sides of the low one, in case the low one wraps in between.
  do {
    hi = pbl_readl(prv_base(rtc) + RTC_TIME_HI_OFFSET);
    lo = pbl_readl(prv_base(rtc) + RTC_TIME_LO_OFFSET);
  } while (hi != pbl_readl(prv_base(rtc) + RTC_TIME_HI_OFFSET));
  *t = (time_t)(((uint64_t)hi << 32) | lo);

  return 0;
}

static int prv_set_time(const struct pbl_rtc *rtc, time_t t) {
  uintptr_t base = prv_base(rtc);

  // Each write keeps the other word of the running time; zero the low word
  // first so it can't carry into the high word between the writes.
  pbl_writel(0U, base + RTC_TIME_LO_OFFSET);
  pbl_writel((uint32_t)((uint64_t)t >> 32), base + RTC_TIME_HI_OFFSET);
  pbl_writel((uint32_t)t, base + RTC_TIME_LO_OFFSET);

  return 0;
}

// The clock counts in 64 bits.
static void prv_get_range(const struct pbl_rtc *rtc, time_t *min, time_t *max) {
  *min = 0;
  *max = INT64_MAX;
}

int pbl_rtc_qemu_init(const struct pbl_device *dev) {
  uintptr_t base = prv_base(PBL_CONTAINER_OF(dev, const struct pbl_rtc, dev));

  // Clear a pending alarm, then disable it.
  pbl_writel(RTC_CTRL_ALARM_IE, base + RTC_CTRL_OFFSET);
  pbl_writel(0U, base + RTC_CTRL_OFFSET);

  return 0;
}

const struct pbl_rtc_ops pbl_rtc_qemu_ops = {
  .get_time = prv_get_time,
  .set_time = prv_set_time,
  .get_range = prv_get_range,
};

#include PBL_DT_INSTANCES(qemu_pebble_rtc_rtc)
