/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <hardware/stm32l5_flash.h>
#include <hardware/stm32l5_icache.h>
#include <hardware/stm32l5_rcc.h>

#define RCC(reg)    (PBL_DT_REG_RCC + STM32L5_RCC_##reg##_OFFSET)
#define FLASH(reg)  (PBL_DT_REG_FLASH + STM32L5_FLASH_##reg##_OFFSET)
#define ICACHE(reg) (PBL_DT_REG_ICACHE + STM32L5_ICACHE_##reg##_OFFSET)

// HPRE: 0xxx divides by 1, 1000 to 1111 by 2 to 512, skipping 32
static uint32_t prv_ahb_div(uint32_t pre) {
  if ((pre & RCC_AHB_PRE_DIVIDED) == 0U) {
    return 1U;
  }

  pre &= ~RCC_AHB_PRE_DIVIDED;

  return 1U << (pre + (pre >= 4U ? 2U : 1U));
}

void pbl_soc_early_init(void) {
  static const uint32_t s_msi_hz[] = STM32L5_MSI_RANGES_HZ;

  // The wait states of the fastest HCLK, which the clock tree may run at
  pbl_modifyl(FLASH_ACR_LATENCY_MASK,
              PBL_FIELD_PREP(FLASH_ACR_LATENCY_MASK, FLASH_ACR_LATENCY_110MHZ), FLASH(ACR));
  while (PBL_FIELD_GET(FLASH_ACR_LATENCY_MASK, pbl_readl(FLASH(ACR))) != FLASH_ACR_LATENCY_110MHZ) {
  }

  // The MSI runs the CPU and the buses, in its range out of reset and with the PLLs off, until
  // the clock tree takes over
  pbl_modifyl(0U, RCC_CR_MSION, RCC(CR));
  while ((pbl_readl(RCC(CR)) & RCC_CR_MSIRDY) == 0U) {
  }
  pbl_modifyl(RCC_CFGR_SW_MASK, PBL_FIELD_PREP(RCC_CFGR_SW_MASK, RCC_CFGR_SW_MSI), RCC(CFGR));
  while (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR))) != RCC_CFGR_SW_MSI) {
  }
  pbl_modifyl(RCC_CR_PLLON | RCC_CR_PLLSAI1ON | RCC_CR_PLLSAI2ON, 0U, RCC(CR));
  pbl_modifyl(RCC_CR_MSIRANGE_MASK,
              PBL_FIELD_PREP(RCC_CR_MSIRANGE_MASK, STM32L5_MSI_RANGE_RESET) | RCC_CR_MSIRGSEL,
              RCC(CR));
  while ((pbl_readl(RCC(CR)) & RCC_CR_MSIRDY) == 0U) {
  }

  // The instruction cache, once the invalidation the reset starts is over
  while ((pbl_readl(ICACHE(SR)) & ICACHE_SR_BUSYF) != 0U) {
  }
  pbl_modifyl(0U, ICACHE_CR_EN, ICACHE(CR));

  // Busy waits count CPU cycles
  pbl_cycles_per_sec_set(s_msi_hz[STM32L5_MSI_RANGE_RESET] /
                         prv_ahb_div(PBL_FIELD_GET(RCC_CFGR_HPRE_MASK, pbl_readl(RCC(CFGR)))));
}
