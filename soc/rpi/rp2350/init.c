/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <devicetree/regs.h>
#include <hardware/rp2350_clocks.h>
#include <hardware/rp2350_reg.h>
#include <hardware/rp2350_rosc.h>

void pbl_soc_early_init(void) {
  // On warm reset (SYSRESETREQ), clk_sys may still be running on PLL_SYS and
  // clk_ref on an auxiliary source. Move both back to ROSC before PLL drivers
  // reset and reconfigure the PLLs.
  pbl_writel(CLOCKS_CLK_SYS_CTRL_SRC,
             PBL_DT_REG_CLOCKS + RP2350_REG_ALIAS_CLR + RP2350_CLOCKS_CLK_SYS_CTRL_OFFSET);
  while ((pbl_readl(PBL_DT_REG_CLOCKS + RP2350_CLOCKS_CLK_SYS_SELECTED_OFFSET) &
          PBL_BIT(CLOCKS_CLK_SYS_CTRL_SRC_REF)) == 0U) {
  }

  pbl_writel(CLOCKS_CLK_REF_CTRL_SRC_MASK,
             PBL_DT_REG_CLOCKS + RP2350_REG_ALIAS_CLR + RP2350_CLOCKS_CLK_REF_CTRL_OFFSET);
  while ((pbl_readl(PBL_DT_REG_CLOCKS + RP2350_CLOCKS_CLK_REF_SELECTED_OFFSET) &
          PBL_BIT(CLOCKS_CLK_REF_CTRL_SRC_ROSC)) == 0U) {
  }

  pbl_cycles_per_sec_set(RP2350_ROSC_RESET_HZ);
}
