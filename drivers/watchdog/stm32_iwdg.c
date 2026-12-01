/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/stm32h7.h>
#include <pbl/drivers/watchdog.h>
#include <pbl/drivers/watchdog/stm32_iwdg.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/stm32_iwdg.h>
#include <hardware/stm32h7_rcc.h>

// The prescaler and reload take up to 5 LSI cycles, about 160 us, to reach the counter domain
#define UPDATE_TIMEOUT_US 1000U

static inline const struct pbl_watchdog_stm32_iwdg *prv_iwdg(const struct pbl_watchdog *wdt) {
  return PBL_CONTAINER_OF(wdt, const struct pbl_watchdog_stm32_iwdg, wdt);
}

static int prv_init(const struct pbl_watchdog *wdt) {
  const struct pbl_watchdog_stm32_iwdg *iwdg = prv_iwdg(wdt);
  uint64_t rate_mhz;
  uint64_t counts;
  uint32_t pr = 0U;
  int ret;

  ret = pbl_device_init(&iwdg->clk.ctrl->dev);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&iwdg->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&iwdg->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  // The counter runs at the clock divided by 4 << PR
  counts = (rate_mhz * CONFIG_WATCHDOG_TIMEOUT_MS) / 1000000U / 4U;
  while (counts > IWDG_RLR_MAX + 1U && pr < IWDG_PR_MAX) {
    counts /= 2U;
    pr++;
  }
  if (counts == 0U || counts > IWDG_RLR_MAX + 1U) {
    return -EINVAL;
  }

  pbl_writel(IWDG_KR_START, iwdg->base + STM32_IWDG_KR_OFFSET);
  pbl_writel(IWDG_KR_UNLOCK, iwdg->base + STM32_IWDG_KR_OFFSET);
  pbl_writel(pr, iwdg->base + STM32_IWDG_PR_OFFSET);
  pbl_writel((uint32_t)counts - 1U, iwdg->base + STM32_IWDG_RLR_OFFSET);
  (void)PBL_POLL_BUSY_US(
      (pbl_readl(iwdg->base + STM32_IWDG_SR_OFFSET) & (IWDG_SR_PVU | IWDG_SR_RVU)) == 0U, 10U,
      UPDATE_TIMEOUT_US);
  pbl_writel(IWDG_KR_RELOAD, iwdg->base + STM32_IWDG_KR_OFFSET);

  return 0;
}

static int prv_feed(const struct pbl_watchdog *wdt) {
  pbl_writel(IWDG_KR_RELOAD, prv_iwdg(wdt)->base + STM32_IWDG_KR_OFFSET);

  return 0;
}

static int prv_reset_cause(const struct pbl_watchdog *wdt, struct pbl_mcu_reboot_reason *cause) {
  uint32_t rsr = pbl_clk_stm32h7_reset_flags(prv_iwdg(wdt)->clk.ctrl, true);

  *cause = (struct pbl_mcu_reboot_reason){
    .brown_out_reset = (rsr & RCC_RSR_BORRSTF) != 0U,
    .pin_reset = (rsr & RCC_RSR_PINRSTF) != 0U,
    .power_on_reset = (rsr & RCC_RSR_PORRSTF) != 0U,
    .software_reset = (rsr & RCC_RSR_SFT1RSTF) != 0U,
    .independent_watchdog_reset = (rsr & RCC_RSR_IWDG1RSTF) != 0U,
    .window_watchdog_reset = (rsr & RCC_RSR_WWDG1RSTF) != 0U,
    .low_power_manager_reset = (rsr & RCC_RSR_LPWR1RSTF) != 0U,
  };

  return 0;
}

const struct pbl_watchdog_ops pbl_watchdog_stm32_iwdg_ops = {
  .init = prv_init,
  .feed = prv_feed,
  .reset_cause = prv_reset_cause,
};

#include PBL_DT_INSTANCES(st_stm32_iwdg)
