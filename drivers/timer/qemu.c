/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/qemu.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#define RTC_TICKS_OFFSET 0x10U
#define RTC_TICKS_HZ     1000U

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  const struct pbl_timer_qemu *qemu = PBL_CONTAINER_OF(cs, const struct pbl_timer_qemu, cs);

  return pbl_readl(qemu->base + RTC_TICKS_OFFSET);
}

const struct pbl_clocksource_ops pbl_timer_qemu_ops = {
  .read = prv_read,
};

int pbl_timer_qemu_init(const struct pbl_device *dev) {
  const struct pbl_timer_qemu *qemu = PBL_CONTAINER_OF(dev, const struct pbl_timer_qemu, cs.dev);

  pbl_clocksource_set_hz(&qemu->cs, RTC_TICKS_HZ);

  return 0;
}

#include PBL_DT_INSTANCES(qemu_pebble_rtc_clocksource)
