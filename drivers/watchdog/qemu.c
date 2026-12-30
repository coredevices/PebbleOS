/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/watchdog/driver.h>
#include <pbl/drivers/watchdog/qemu.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

// ARM CMSDK APB watchdog, clocked from the 1 MHz reference clock. The first
// expiry raises the timeout line, the second resets the machine, so the load
// value is half the timeout.
#define WDOG_LOAD    0x000U
#define WDOG_CONTROL 0x008U
#define WDOG_INTCLR  0x00CU
#define WDOG_LOCK    0xC00U

#define WDOG_CONTROL_INTEN (1U << 0)
#define WDOG_CONTROL_RESEN (1U << 1)
#define WDOG_UNLOCK        0x1ACCE551U

#define WDOG_CLK_HZ 1000000U

static inline uintptr_t prv_base(const struct pbl_watchdog *wdt) {
  return PBL_CONTAINER_OF(wdt, const struct pbl_watchdog_qemu, wdt)->base;
}

static int prv_start(const struct pbl_watchdog *wdt) {
  pbl_writel(WDOG_CONTROL_INTEN | WDOG_CONTROL_RESEN, prv_base(wdt) + WDOG_CONTROL);

  return 0;
}

static int prv_stop(const struct pbl_watchdog *wdt) {
  pbl_writel(0U, prv_base(wdt) + WDOG_CONTROL);

  return 0;
}

static int prv_init(const struct pbl_watchdog *wdt) {
  pbl_writel(WDOG_UNLOCK, prv_base(wdt) + WDOG_LOCK);
  pbl_writel(((uint64_t)WDOG_CLK_HZ * CONFIG_WATCHDOG_TIMEOUT_MS) / 1000U / 2U,
             prv_base(wdt) + WDOG_LOAD);

  return prv_start(wdt);
}

static int prv_feed(const struct pbl_watchdog *wdt) {
  pbl_writel(1U, prv_base(wdt) + WDOG_INTCLR);

  return 0;
}

const struct pbl_watchdog_ops pbl_watchdog_qemu_ops = {
  .init = prv_init,
  .feed = prv_feed,
  .start = prv_start,
  .stop = prv_stop,
};

#include PBL_DT_INSTANCES(qemu_pebble_wdog)
