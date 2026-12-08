/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/watchdog/pac55xx.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/pac55xx_wwdt.h>

// A feed is accepted while the counter is below the window: the largest count keeps it open
#define CDV_MAX (WWDT_CDCTL_CDV_MASK - 1U)

static inline const struct pbl_watchdog_pac55xx *prv_wwdt(const struct pbl_watchdog *wdt) {
  return PBL_CONTAINER_OF(wdt, const struct pbl_watchdog_pac55xx, wdt);
}

static inline uint32_t prv_getreg(const struct pbl_watchdog_pac55xx *wwdt, uint32_t offset) {
  return pbl_readl(wwdt->base + offset);
}

static inline void prv_putreg(const struct pbl_watchdog_pac55xx *wwdt, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, wwdt->base + offset);
}

// Writes need the registers unlocked, and reads them locked again
static void prv_write(const struct pbl_watchdog_pac55xx *wwdt, uint32_t offset, uint32_t value) {
  pbl_irq_lock();
  prv_putreg(wwdt, PAC55XX_WWDT_LOCK_OFFSET, WWDT_LOCK_WRITE);
  prv_putreg(wwdt, offset, value);
  prv_putreg(wwdt, PAC55XX_WWDT_LOCK_OFFSET, WWDT_LOCK_READ);
  pbl_irq_unlock();
}

static int prv_init(const struct pbl_watchdog *wdt) {
  const struct pbl_watchdog_pac55xx *wwdt = prv_wwdt(wdt);
  uint64_t rate_mhz;
  uint64_t counts;
  uint32_t div = 0U;
  int ret;

  ret = pbl_clk_get_rate(&wwdt->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  // The counter runs at the clock divided by 1 << CLKDIV
  counts = (rate_mhz * CONFIG_WATCHDOG_TIMEOUT_MS) / 1000000U;
  while (counts > CDV_MAX && div < WWDT_CTL_CLKDIV_MAX) {
    counts /= 2U;
    div++;
  }
  if (counts == 0U || counts > CDV_MAX) {
    return -EINVAL;
  }

  prv_write(wwdt, PAC55XX_WWDT_CTL_OFFSET, 0U);
  prv_write(wwdt, PAC55XX_WWDT_FLAG_OFFSET, WWDT_FLAG_RSTF);
  prv_write(wwdt, PAC55XX_WWDT_CDCTL_OFFSET,
            PBL_FIELD_PREP(WWDT_CDCTL_WINDOW_MASK, WWDT_CDCTL_CDV_MASK) |
                PBL_FIELD_PREP(WWDT_CDCTL_CDV_MASK, (uint32_t)counts));
  prv_write(wwdt, PAC55XX_WWDT_CTL_OFFSET,
            WWDT_CTL_EN | WWDT_CTL_RSTEN | WWDT_CTL_CLKSEL_ROSC |
                PBL_FIELD_PREP(WWDT_CTL_CLKDIV_MASK, div));

  return 0;
}

static int prv_feed(const struct pbl_watchdog *wdt) {
  prv_write(prv_wwdt(wdt), PAC55XX_WWDT_CLEAR_OFFSET, 0U);

  return 0;
}

static bool prv_is_running(const struct pbl_watchdog *wdt) {
  const struct pbl_watchdog_pac55xx *wwdt = prv_wwdt(wdt);

  prv_putreg(wwdt, PAC55XX_WWDT_LOCK_OFFSET, WWDT_LOCK_READ);

  return (prv_getreg(wwdt, PAC55XX_WWDT_CTL_OFFSET) & WWDT_CTL_EN) != 0U;
}

static int prv_set_enabled(const struct pbl_watchdog *wdt, bool enabled) {
  const struct pbl_watchdog_pac55xx *wwdt = prv_wwdt(wdt);
  uint32_t ctl = prv_getreg(wwdt, PAC55XX_WWDT_CTL_OFFSET);

  // Enabling loads the count-down value again
  prv_write(wwdt, PAC55XX_WWDT_CTL_OFFSET, enabled ? (ctl | WWDT_CTL_EN) : (ctl & ~WWDT_CTL_EN));

  return 0;
}

static int prv_start(const struct pbl_watchdog *wdt) {
  return prv_set_enabled(wdt, true);
}

static int prv_stop(const struct pbl_watchdog *wdt) {
  return prv_set_enabled(wdt, false);
}

const struct pbl_watchdog_ops pbl_watchdog_pac55xx_ops = {
  .init = prv_init,
  .feed = prv_feed,
  .is_running = prv_is_running,
  .start = prv_start,
  .stop = prv_stop,
};

#include PBL_DT_INSTANCES(qorvo_pac55723_wwdt)
