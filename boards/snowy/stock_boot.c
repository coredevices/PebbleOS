/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

//! Stock bootloader hand-over. Included by snowy.c.

#include <stdint.h>

#include <pbl/kernel/mmio.h>

#include <devicetree/regs.h>
#include <hardware/stm32_iwdg.h>
#include <hardware/stm32f4_dbgmcu.h>

void board_stock_boot_early_init(void) {
  // Debug in sleep, STOP and standby off
  pbl_modifyl(
      STM32F4_DBGMCU_CR_DBG_SLEEP | STM32F4_DBGMCU_CR_DBG_STOP | STM32F4_DBGMCU_CR_DBG_STANDBY, 0U,
      STM32F4_DBGMCU_BASE + STM32F4_DBGMCU_CR_OFFSET);

  // Feed the stock bootloader's IWDG
  pbl_writel(IWDG_KR_RELOAD, PBL_DT_REG_IWDG + STM32_IWDG_KR_OFFSET);
}
