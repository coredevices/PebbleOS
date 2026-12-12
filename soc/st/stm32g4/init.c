/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <hardware/stm32g4_flash.h>
#include <hardware/stm32g4_rcc.h>

#define RCC(reg)   (PBL_DT_REG_RCC + STM32G4_RCC_##reg##_OFFSET)
#define FLASH(reg) (PBL_DT_REG_FLASH + STM32G4_FLASH_##reg##_OFFSET)

// HPRE: 0xxx divides by 1, 1000 to 1111 by 2 to 512, skipping 32
static uint32_t prv_ahb_div(uint32_t pre) {
  if ((pre & RCC_AHB_PRE_DIVIDED) == 0U) {
    return 1U;
  }

  pre &= ~RCC_AHB_PRE_DIVIDED;

  return 1U << (pre + (pre >= 4U ? 2U : 1U));
}

void pbl_soc_early_init(void) {
  // The wait states of the fastest HCLK, which the clock tree may run at, with prefetch and the
  // caches
  pbl_modifyl(FLASH_ACR_LATENCY_MASK,
              PBL_FIELD_PREP(FLASH_ACR_LATENCY_MASK, FLASH_ACR_LATENCY_170MHZ) | FLASH_ACR_PRFTEN |
                  FLASH_ACR_ICEN | FLASH_ACR_DCEN,
              FLASH(ACR));
  while (PBL_FIELD_GET(FLASH_ACR_LATENCY_MASK, pbl_readl(FLASH(ACR))) != FLASH_ACR_LATENCY_170MHZ) {
  }

  // HSI16 runs the CPU and the buses until the clock tree takes over
  pbl_modifyl(0U, RCC_CR_HSION, RCC(CR));
  while ((pbl_readl(RCC(CR)) & RCC_CR_HSIRDY) == 0U) {
  }
  pbl_modifyl(RCC_CFGR_SW_MASK, PBL_FIELD_PREP(RCC_CFGR_SW_MASK, RCC_CFGR_SW_HSI16), RCC(CFGR));
  while (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR))) != RCC_CFGR_SW_HSI16) {
  }

  // Busy waits count CPU cycles
  pbl_cycles_per_sec_set(STM32G4_HSI16_HZ /
                         prv_ahb_div(PBL_FIELD_GET(RCC_CFGR_HPRE_MASK, pbl_readl(RCC(CFGR)))));
}
