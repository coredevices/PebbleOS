/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <hardware/gd32e50x_fmc.h>
#include <hardware/gd32e50x_rcu.h>

#define RCU(reg) (PBL_DT_REG_RCU + GD32E50X_RCU_##reg##_OFFSET)
#define FMC(reg) (PBL_DT_REG_FMC + GD32E50X_FMC_##reg##_OFFSET)

void pbl_soc_early_init(void) {
  // The wait states of the fastest HCLK, which the clock tree may run at
  pbl_modifyl(FMC_WS_WSCNT_MASK, PBL_FIELD_PREP(FMC_WS_WSCNT_MASK, FMC_WS_WSCNT_180MHZ), FMC(WS));

  // IRC8M runs the CPU and the buses, undivided, until the clock tree takes over
  pbl_modifyl(0U, RCU_CTL_IRC8MEN, RCU(CTL));
  while ((pbl_readl(RCU(CTL)) & RCU_CTL_IRC8MSTB) == 0U) {
  }
  pbl_modifyl(
      RCU_CFG0_SCS_MASK | RCU_CFG0_AHBPSC_MASK | RCU_CFG0_APB1PSC_MASK | RCU_CFG0_APB2PSC_MASK,
      PBL_FIELD_PREP(RCU_CFG0_SCS_MASK, RCU_CFG0_SCS_IRC8M), RCU(CFG0));
  while (PBL_FIELD_GET(RCU_CFG0_SCSS_MASK, pbl_readl(RCU(CFG0))) != RCU_CFG0_SCS_IRC8M) {
  }

  // Busy waits count CPU cycles
  pbl_cycles_per_sec_set(GD32E50X_IRC8M_HZ);
}
