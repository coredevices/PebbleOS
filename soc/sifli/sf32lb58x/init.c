/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <hardware/sf32lb52_wdt.h>
#include <hardware/sf32lb58_hpsys_aon.h>
#include <hardware/sf32lb58_hpsys_rcc.h>
#include <hardware/sf32lb58_lpsys_aon.h>
#include <hardware/sf32lb58_pmuc.h>
#include <lpsys.h>

#define HPSYS_AON(reg) (PBL_DT_REG_HPSYS_AON + SF32LB58_HPSYS_AON_##reg##_OFFSET)
#define HPSYS_RCC(reg) (PBL_DT_REG_HPSYS_RCC + SF32LB58_HPSYS_RCC_##reg##_OFFSET)
#define WDT1(reg)      (PBL_DT_REG_WDT1 + SF32LB52_WDT_##reg##_OFFSET)

#define SYSCLK_HZ   48000000U
#define DLL_STEP_HZ 24000000U

static uint32_t prv_hclk_hz(void) {
  uint32_t hdiv = PBL_FIELD_GET(HPSYS_RCC_CFGR_HDIV_MASK, pbl_readl(HPSYS_RCC(CFGR)));
  uint32_t sys = SYSCLK_HZ;

  if (PBL_FIELD_GET(HPSYS_RCC_CSR_SEL_SYS_MASK, pbl_readl(HPSYS_RCC(CSR))) ==
      HPSYS_RCC_CSR_SEL_SYS_DLL1) {
    uint32_t dll = pbl_readl(HPSYS_RCC(DLL1CR));

    sys = (PBL_FIELD_GET(HPSYS_RCC_DLLCR_STG_MASK, dll) + 1U) * DLL_STEP_HZ;
    if ((dll & HPSYS_RCC_DLLCR_OUT_DIV2_EN) != 0U) {
      sys /= 2U;
    }
  }

  return sys / (hdiv != 0U ? hdiv : 1U);
}

// Starts the global timer of both subsystems in sync. LPSYS must be awake.
static void prv_gtimer_start(void) {
  pbl_modifyl(0U, LPSYS_AON_CR1_GTIM_EN, PBL_DT_REG_LPSYS_AON + SF32LB58_LPSYS_AON_CR1_OFFSET);
  pbl_modifyl(0U, HPSYS_AON_CR1_GTIM_EN, HPSYS_AON(CR1));
  pbl_writel(1U, HPSYS_AON(GTIMR));
}

void pbl_soc_early_init(void) {
  // Busy waits count cycles, and the boot ROM may have left any clock running
  pbl_cycles_per_sec_set(prv_hclk_hz());

  // HXT48 runs the CPU and the peripherals until the clock tree takes over
  pbl_modifyl(0U, HPSYS_AON_ACR_HXT48_REQ, HPSYS_AON(ACR));
  while ((pbl_readl(HPSYS_AON(ACR)) & HPSYS_AON_ACR_HXT48_RDY) == 0U) {
  }
  if (PBL_FIELD_GET(HPSYS_RCC_CSR_SEL_SYS_MASK, pbl_readl(HPSYS_RCC(CSR))) ==
      HPSYS_RCC_CSR_SEL_SYS_HRC48) {
    pbl_modifyl(HPSYS_RCC_CSR_SEL_SYS_MASK,
                PBL_FIELD_PREP(HPSYS_RCC_CSR_SEL_SYS_MASK, HPSYS_RCC_CSR_SEL_SYS_HXT48),
                HPSYS_RCC(CSR));
    pbl_cycles_per_sec_set(prv_hclk_hz());
  }
  pbl_modifyl(0U, HPSYS_RCC_CSR_SEL_PERI, HPSYS_RCC(CSR));

  // Waking up from hibernate leaves it requested
  pbl_modifyl(PMUC_CR_HIBER_EN, 0U, PBL_DT_REG_PMUC + SF32LB58_PMUC_CR_OFFSET);

  // Lowest retention voltage in deep sleep, as the vendor sets it
  pbl_modifyl(PMUC_VRET_CR_VBIT_MASK, PBL_FIELD_PREP(PMUC_VRET_CR_VBIT_MASK, 1U),
              PBL_DT_REG_PMUC + SF32LB58_PMUC_VRET_CR_OFFSET);

  // For good: the boot flash and the PB pads are in LPSYS
  soc_sf32lb_lpsys_wake();
  soc_sf32lb_lpsys_halt();
  prv_gtimer_start();

#ifndef CONFIG_WATCHDOG
  // The boot ROM may leave its watchdog running
  pbl_writel(WDT_CCR_STOP, WDT1(CCR));
  (void)PBL_POLL_BUSY_US((pbl_readl(WDT1(SR)) & WDT_SR_WDT_ACTIVE) == 0U, 1U, 48000U);
#endif
}
