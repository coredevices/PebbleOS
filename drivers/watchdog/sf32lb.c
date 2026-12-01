/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/watchdog.h>
#include <pbl/drivers/watchdog/sf32lb.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <devicetree/regs.h>

#ifdef CONFIG_SOC_SF32LB57
#include <hardware/sf32lb57_pmuc.h>
#include <hardware/sf32lb57_wdt.h>

#define WDT(reg)  SF32LB57_WDT_##reg##_OFFSET
#define PMUC(reg) SF32LB57_PMUC_##reg##_OFFSET
#else
#include <hardware/sf32lb52_hpsys_cfg.h>
#include <hardware/sf32lb52_pmuc.h>
#include <hardware/sf32lb52_wdt.h>

#define WDT(reg)  SF32LB52_WDT_##reg##_OFFSET
#define PMUC(reg) SF32LB52_PMUC_##reg##_OFFSET
#endif

#ifdef CONFIG_SOC_SF32LB57
#define WSR_WDT_RESET PMUC_WSR_IWDTRST
#else
#define WSR_WDT_RESET PMUC_WSR_WDT1
#endif

#define WDT_CMD_TIMEOUT_US 48000U

static inline const struct pbl_watchdog_sf32lb *prv_sf32lb(const struct pbl_watchdog *wdt) {
  return PBL_CONTAINER_OF(wdt, const struct pbl_watchdog_sf32lb, wdt);
}

static inline uint32_t prv_pmuc_getreg(uint32_t offset) {
  return pbl_readl(PBL_DT_REG_PMUC + offset);
}

static inline void prv_pmuc_putreg(uint32_t offset, uint32_t value) {
  pbl_writel(value, PBL_DT_REG_PMUC + offset);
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

  ret = pbl_device_init(&sf32lb->clk.ctrl->dev);
  if (ret != 0) {
    return ret;
  }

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
  pbl_modifyl(0U, PMUC_WER_IWDT, PBL_DT_REG_PMUC + PMUC(WER));
#else
  pbl_modifyl(0U, PMUC_WER_WDT1, PBL_DT_REG_PMUC + PMUC(WER));
  pbl_modifyl(0U, HPSYS_CFG_SYSCR_WDT1_REBOOT, sf32lb->cfg + SF32LB52_HPSYS_CFG_SYSCR_OFFSET);
#endif

  return prv_start(wdt);
}

static int prv_reset_cause(const struct pbl_watchdog *wdt, struct pbl_mcu_reboot_reason *cause) {
  uint32_t wsr = prv_pmuc_getreg(PMUC(WSR));

  (void)wdt;

  prv_pmuc_putreg(PMUC(WCR), 0xffffffffU);

  *cause = (struct pbl_mcu_reboot_reason){
#ifdef CONFIG_SOC_SF32LB57
    .independent_watchdog_reset = (wsr & WSR_WDT_RESET) != 0U,
#else
    .pin_reset = (wsr & (PMUC_WSR_PIN0 | PMUC_WSR_PIN1)) != 0U,
    .window_watchdog_reset = (wsr & WSR_WDT_RESET) != 0U,
#endif
  };

  return 0;
}

const struct pbl_watchdog_ops pbl_watchdog_sf32lb_ops = {
  .init = prv_init,
  // Restarting the countdown is starting it again
  .feed = prv_start,
  .start = prv_start,
  .stop = prv_stop,
  .reset_cause = prv_reset_cause,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_wdt)
#include PBL_DT_INSTANCES(sifli_sf32lb57_iwdt)
