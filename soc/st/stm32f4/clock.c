/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/stm32/clock.h>

#include <devicetree/regs.h>
#include <hardware/stm32f4_rcc.h>

void soc_stm32_clock_set(enum soc_stm32_bus bus, uint32_t mask, bool enable) {
  uintptr_t reg;

  switch (bus) {
    case SOC_STM32_AHB1:
      reg = PBL_DT_REG_RCC + STM32F4_RCC_ENR_OFFSET(0);
      break;
    case SOC_STM32_AHB2:
      reg = PBL_DT_REG_RCC + STM32F4_RCC_ENR_OFFSET(1);
      break;
    case SOC_STM32_AHB3:
      reg = PBL_DT_REG_RCC + STM32F4_RCC_ENR_OFFSET(2);
      break;
    case SOC_STM32_APB1:
      reg = PBL_DT_REG_RCC + STM32F4_RCC_ENR_OFFSET(4);
      break;
    default:
      reg = PBL_DT_REG_RCC + STM32F4_RCC_ENR_OFFSET(5);
      break;
  }

  // The clk class's lock
  pbl_irq_lock();
  if (enable) {
    pbl_writel(pbl_readl(reg) | mask, reg);
  } else {
    pbl_writel(pbl_readl(reg) & ~mask, reg);
  }
  // Delay before access
  (void)pbl_readl(reg);
  pbl_irq_unlock();
}
