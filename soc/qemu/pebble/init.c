/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/init.h>
#include <pbl/kernel/time.h>

void pbl_soc_early_init(void) {
#ifdef CONFIG_ARCH_RISCV
  // The timer of the hart stands for the cycle counter
  pbl_cycles_per_sec_set(PBL_DT_PROP_CPUS_TIMEBASE_FREQUENCY);
#else
  // The emulated CPU counts cycles at 64 MHz
  pbl_cycles_per_sec_set(64000000U);
#endif
}
