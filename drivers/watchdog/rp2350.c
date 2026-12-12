/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/syscon.h>
#include <pbl/drivers/watchdog/driver.h>
#include <pbl/drivers/watchdog/rp2350.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_psm.h>
#include <hardware/rp2350_reg.h>
#include <hardware/rp2350_watchdog.h>

// Overwrite any bootrom reboot magic so a watchdog reset boots normally.
#define WATCHDOG_NON_REBOOT_MAGIC 0x6ab73121U

static inline const struct pbl_watchdog_rp2350 *prv_wdt(const struct pbl_watchdog *wdt) {
  return PBL_CONTAINER_OF(wdt, const struct pbl_watchdog_rp2350, wdt);
}

static int prv_init(const struct pbl_watchdog *dev) {
  const struct pbl_watchdog_rp2350 *wdt = prv_wdt(dev);
  uint64_t rate_mhz;
  uint64_t ticks;
  int ret;

  ret = pbl_clk_enable(&wdt->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&wdt->clk, &rate_mhz);
  if (ret != 0) {
    (void)pbl_clk_disable(&wdt->clk);
    return ret;
  }

  ticks = (rate_mhz * CONFIG_WATCHDOG_TIMEOUT_MS) / (PBL_MILLIHZ_PER_HZ * PBL_MSEC_PER_SEC);
  if (ticks == 0ULL || ticks > RP2350_WATCHDOG_LOAD_MASK) {
    (void)pbl_clk_disable(&wdt->clk);
    return -EINVAL;
  }

  ret = pbl_syscon_update_bits(wdt->psm, RP2350_PSM_WDSEL_OFFSET, RP2350_PSM_WDSEL_ALL,
                               RP2350_PSM_WDSEL_DEFAULT);
  if (ret != 0) {
    (void)pbl_clk_disable(&wdt->clk);
    return ret;
  }

  wdt->state->reload = (uint32_t)ticks;

  pbl_writel(RP2350_WATCHDOG_CTRL_ENABLE,
             wdt->base + RP2350_REG_ALIAS_CLR + RP2350_WATCHDOG_CTRL_OFFSET);
  pbl_writel(RP2350_WATCHDOG_CTRL_PAUSE_DBG0 | RP2350_WATCHDOG_CTRL_PAUSE_DBG1 |
                 RP2350_WATCHDOG_CTRL_PAUSE_JTAG,
             wdt->base + RP2350_REG_ALIAS_SET + RP2350_WATCHDOG_CTRL_OFFSET);
  pbl_writel(WATCHDOG_NON_REBOOT_MAGIC, wdt->base + RP2350_WATCHDOG_SCRATCH4_OFFSET);
  pbl_writel(wdt->state->reload, wdt->base + RP2350_WATCHDOG_LOAD_OFFSET);
  pbl_writel(RP2350_WATCHDOG_CTRL_ENABLE,
             wdt->base + RP2350_REG_ALIAS_SET + RP2350_WATCHDOG_CTRL_OFFSET);

  return 0;
}

static int prv_feed(const struct pbl_watchdog *dev) {
  const struct pbl_watchdog_rp2350 *wdt = prv_wdt(dev);
  uint32_t reload = (wdt->state->reload != 0U) ? wdt->state->reload : RP2350_WATCHDOG_LOAD_MASK;

  pbl_writel(reload, wdt->base + RP2350_WATCHDOG_LOAD_OFFSET);

  return 0;
}

static bool prv_is_running(const struct pbl_watchdog *dev) {
  const struct pbl_watchdog_rp2350 *wdt = prv_wdt(dev);

  return (pbl_readl(wdt->base + RP2350_WATCHDOG_CTRL_OFFSET) & RP2350_WATCHDOG_CTRL_ENABLE) != 0U;
}

static int prv_start(const struct pbl_watchdog *dev) {
  const struct pbl_watchdog_rp2350 *wdt = prv_wdt(dev);

  pbl_writel(wdt->state->reload, wdt->base + RP2350_WATCHDOG_LOAD_OFFSET);
  pbl_writel(RP2350_WATCHDOG_CTRL_ENABLE,
             wdt->base + RP2350_REG_ALIAS_SET + RP2350_WATCHDOG_CTRL_OFFSET);

  return 0;
}

static int prv_stop(const struct pbl_watchdog *dev) {
  const struct pbl_watchdog_rp2350 *wdt = prv_wdt(dev);

  pbl_writel(RP2350_WATCHDOG_CTRL_ENABLE,
             wdt->base + RP2350_REG_ALIAS_CLR + RP2350_WATCHDOG_CTRL_OFFSET);

  return 0;
}

const struct pbl_watchdog_ops pbl_watchdog_rp2350_ops = {
  .init = prv_init,
  .feed = prv_feed,
  .is_running = prv_is_running,
  .start = prv_start,
  .stop = prv_stop,
};

#include PBL_DT_INSTANCES(raspberrypi_rp2350_watchdog)
