/* SPDX-FileCopyrightText: 2026 Brian Silvestri */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <devicetree/regs.h>
#include <hardware/stm32f4_rcc.h>

#define RCC(reg) (PBL_DT_REG_RCC + STM32F4_RCC_##reg##_OFFSET)

#ifdef CONFIG_BOARD_STOCK_BOOT_SNOWY
// In the board: what the stock bootloader hands over
void board_stock_boot_early_init(void);
#endif

void pbl_soc_early_init(void) {
  // CPU and buses on the HSI until the clock tree is set up
  pbl_modifyl(0U, STM32F4_RCC_CR_HSION, RCC(CR));
  while ((pbl_readl(RCC(CR)) & STM32F4_RCC_CR_HSIRDY) == 0U) {
  }
  pbl_writel(0U, RCC(CFGR));
  while (PBL_FIELD_GET(STM32F4_RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR))) !=
         STM32F4_RCC_CFGR_SWS_HSI) {
  }
  pbl_modifyl(STM32F4_RCC_CR_HSEON | STM32F4_RCC_CR_CSSON | STM32F4_RCC_CR_PLLON |
                  STM32F4_RCC_CR_HSEBYP | STM32F4_RCC_CR_PLLI2SON,
              0U, RCC(CR));
  pbl_writel(0U, RCC(CIR));

  // Busy waits count CPU cycles
  pbl_cycles_per_sec_set(STM32F4_HSI_HZ);

#ifdef CONFIG_BOARD_STOCK_BOOT_SNOWY
  board_stock_boot_early_init();
#endif
}
