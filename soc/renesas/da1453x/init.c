/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>

#include <hardware/da1453x_crg_aon.h>
#include <hardware/da1453x_gpreg.h>

// The system clock out of the boot ROM: RC32M halved
#define BOOT_SYS_CLK_HZ 16000000U

void pbl_soc_early_init(void) {
  pbl_cycles_per_sec_set(BOOT_SYS_CLK_HZ);

  // It runs out of reset, resetting the system in 2.6 s: its driver starts it again
  pbl_writew(GPREG_FREEZE_WDOG, PBL_DT_REG_GPREG + DA1453X_GPREG_SET_FREEZE_OFFSET);

  // The boot ROM leaves the pads latched: no pin follows its registers until they open
  pbl_writew(CRG_AON_PAD_LATCH_EN, PBL_DT_REG_CRG_AON + DA1453X_CRG_AON_PAD_LATCH_OFFSET);
}
