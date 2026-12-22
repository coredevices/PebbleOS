/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/syscon.h>
#include <pbl/drivers/watchdog/driver.h>
#include <pbl/drivers/watchdog/sf32lb.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#ifdef CONFIG_SOC_SF32LB57
#include <hardware/sf32lb57_pmuc.h>
#include <hardware/sf32lb57_wdt.h>

#define WDT(reg)  SF32LB57_WDT_##reg##_OFFSET
#define PMUC(reg) SF32LB57_PMUC_##reg##_OFFSET
#elif defined(CONFIG_SOC_SF32LB58)
#include <hardware/sf32lb52_wdt.h>
#include <hardware/sf32lb58_hpsys_cfg.h>
#include <hardware/sf32lb58_pmuc.h>

#define WDT(reg)       SF32LB52_WDT_##reg##_OFFSET
#define PMUC(reg)      SF32LB58_PMUC_##reg##_OFFSET
#define HPSYS_CFG(reg) SF32LB58_HPSYS_CFG_##reg##_OFFSET
#else
#include <hardware/sf32lb52_hpsys_cfg.h>
#include <hardware/sf32lb52_pmuc.h>
#include <hardware/sf32lb52_wdt.h>

#define WDT(reg)       SF32LB52_WDT_##reg##_OFFSET
#define PMUC(reg)      SF32LB52_PMUC_##reg##_OFFSET
#define HPSYS_CFG(reg) SF32LB52_HPSYS_CFG_##reg##_OFFSET
#endif

#define WDT_CMD_TIMEOUT_US 48000U

static inline const struct pbl_watchdog_sf32lb *prv_sf32lb(const struct pbl_watchdog *wdt) {
  return PBL_CONTAINER_OF(wdt, const struct pbl_watchdog_sf32lb, wdt);
}

static void prv_command(const struct pbl_watchdog_sf32lb *sf32lb, uint32_t cmd, bool active) {
  pbl_writel(cmd, sf32lb->base + WDT(CCR));

  (void)PBL_POLL_BUSY_US(((pbl_readl(sf32lb->base + WDT(SR)) & WDT_SR_WDT_ACTIVE) != 0U) == active,
                         1U, WDT_CMD_TIMEOUT_US);
}

static int prv_start(const struct pbl_watchdog *wdt) {
  prv_command(prv_sf32lb(wdt), WDT_CCR_START, true);

  return 0;
}

static int prv_stop(const struct pbl_watchdog *wdt) {
  pbl_busy_wait_us(1000U);
  prv_command(prv_sf32lb(wdt), WDT_CCR_STOP, false);
  pbl_busy_wait_us(1000U);

  return 0;
}

static int prv_init(const struct pbl_watchdog *wdt) {
  const struct pbl_watchdog_sf32lb *sf32lb = prv_sf32lb(wdt);
  uint64_t rate_mhz;
  uint32_t val;
  int ret;

  ret = pbl_clk_enable(&sf32lb->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&sf32lb->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  sf32lb->state->reload = (uint32_t)((rate_mhz * CONFIG_WATCHDOG_TIMEOUT_MS) / 1000000U);
  if (sf32lb->state->reload == 0U) {
    return -EINVAL;
  }

  (void)prv_stop(wdt);

  // Reset only, no interrupt
  val = pbl_readl(sf32lb->base + WDT(CR));
  pbl_writel(val & ~WDT_CR_RESPONSE_MODE, sf32lb->base + WDT(CR));

  pbl_writel(sf32lb->state->reload, sf32lb->base + WDT(CVR0));

#ifdef CONFIG_SOC_SF32LB57
  // Only the IWDT resets the system
  ret = pbl_syscon_update_bits(sf32lb->pmuc, PMUC(WER), PMUC_WER_IWDT, PMUC_WER_IWDT);
  if (ret != 0) {
    return ret;
  }
#else
  ret = pbl_syscon_update_bits(sf32lb->pmuc, PMUC(WER), PMUC_WER_WDT1, PMUC_WER_WDT1);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_syscon_update_bits(sf32lb->cfg, HPSYS_CFG(SYSCR), HPSYS_CFG_SYSCR_WDT1_REBOOT,
                               HPSYS_CFG_SYSCR_WDT1_REBOOT);
  if (ret != 0) {
    return ret;
  }
#endif

  return prv_start(wdt);
}

const struct pbl_watchdog_ops pbl_watchdog_sf32lb_ops = {
  .init = prv_init,
  // Restarting the countdown is starting it again
  .feed = prv_start,
  .start = prv_start,
  .stop = prv_stop,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_wdt)
#include PBL_DT_INSTANCES(sifli_sf32lb57_iwdt)
#include PBL_DT_INSTANCES(sifli_sf32lb58_wdt)
