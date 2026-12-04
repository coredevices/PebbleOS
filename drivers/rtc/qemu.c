/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/drivers/rtc/qemu.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#define RTC_TIME_LO_OFFSET 0x00U
#define RTC_CTRL_OFFSET    0x0CU

#define RTC_CTRL_ALARM_IE (1U << 0)

static inline uintptr_t prv_base(const struct pbl_rtc *rtc) {
  return PBL_CONTAINER_OF(rtc, const struct pbl_rtc_qemu, rtc)->base;
}

static int prv_get_time(const struct pbl_rtc *rtc, time_t *t) {
  *t = (time_t)pbl_readl(prv_base(rtc) + RTC_TIME_LO_OFFSET);

  return 0;
}

static int prv_set_time(const struct pbl_rtc *rtc, time_t t) {
  pbl_writel((uint32_t)t, prv_base(rtc) + RTC_TIME_LO_OFFSET);

  return 0;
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
};

#include PBL_DT_INSTANCES(qemu_pebble_rtc_rtc)
