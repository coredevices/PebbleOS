/* SPDX-FileCopyrightText: 2026 Brian Silvestri */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <hardware/stm32f4_flash.h>
#include <hardware/stm32f4_rcc.h>

#define RCC(reg)   (PBL_DT_REG_RCC + STM32F4_RCC_##reg##_OFFSET)
#define FLASH(reg) (PBL_DT_REG_FLASH + STM32F4_FLASH_##reg##_OFFSET)

void pbl_soc_early_init(void) {
  // The wait states of the fastest HCLK, which the clock tree may run at, with prefetch and the
  // caches
  pbl_modifyl(FLASH_ACR_LATENCY_MASK,
              PBL_FIELD_PREP(FLASH_ACR_LATENCY_MASK, FLASH_ACR_LATENCY_168MHZ) | FLASH_ACR_PRFTEN |
                  FLASH_ACR_ICEN | FLASH_ACR_DCEN,
              FLASH(ACR));
  while (PBL_FIELD_GET(FLASH_ACR_LATENCY_MASK, pbl_readl(FLASH(ACR))) != FLASH_ACR_LATENCY_168MHZ) {
  }

  // The HSI runs the CPU and the buses, undivided, until the clock tree takes over
  pbl_modifyl(0U, RCC_CR_HSION, RCC(CR));
  while ((pbl_readl(RCC(CR)) & RCC_CR_HSIRDY) == 0U) {
  }
  pbl_writel(0U, RCC(CFGR));
  while (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR))) != RCC_CFGR_SWS_HSI) {
  }
  pbl_modifyl(RCC_CR_HSEON | RCC_CR_CSSON | RCC_CR_PLLON | RCC_CR_HSEBYP | RCC_CR_PLLI2SON, 0U,
              RCC(CR));
  pbl_writel(0U, RCC(CIR));

  // Busy waits count CPU cycles
  pbl_cycles_per_sec_set(STM32F4_HSI_HZ);
}
