/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/barrier.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>

#include <hardware/rp2350_clocks.h>
#include <hardware/rp2350_qmi.h>
#include <hardware/rp2350_reg.h>
#include <hardware/rp2350_rosc.h>

#define QMI_EARLY_CLKDIV 8U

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

#ifdef CONFIG_XIP
  // Keep bootrom 03h reads in spec across clk_sys ramp until QMI takes over.
  const uint32_t timing = pbl_readl(PBL_DT_REG_QMI + RP2350_QMI_M0_TIMING_OFFSET);
  const uint32_t clkdiv = PBL_FIELD_GET(RP2350_QMI_M0_TIMING_CLKDIV_MASK, timing);

  if (clkdiv != 0U && clkdiv < QMI_EARLY_CLKDIV) {
    pbl_writel((timing & ~RP2350_QMI_M0_TIMING_CLKDIV_MASK) |
                   PBL_FIELD_PREP(RP2350_QMI_M0_TIMING_CLKDIV_MASK, QMI_EARLY_CLKDIV),
               PBL_DT_REG_QMI + RP2350_QMI_M0_TIMING_OFFSET);
    pbl_writeb(0U, PBL_DT_REG_XIP_MAINT + RP2350_XIP_CACHE_OP_INVALIDATE_ADDR);
    pbl_mb();
    (void)pbl_readl(PBL_DT_REG_QMI_QMI_MM);
    pbl_mb();
  }
#endif
}
