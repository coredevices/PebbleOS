/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#define SYSCTRL_RESET_REASON 0x14U

#define RESET_REASON_POR  (1U << 0)
#define RESET_REASON_SOFT (1U << 1)
#define RESET_REASON_WDOG (1U << 2)

#include <pbl/devicetree.h>
#include <pbl/drivers/reset_cause/driver.h>
#include <pbl/drivers/reset_cause/qemu.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

static inline uintptr_t prv_base(const struct pbl_reset_cause *rc) {
  return PBL_CONTAINER_OF(rc, const struct pbl_reset_cause_qemu, rc)->base;
}

static int prv_read(const struct pbl_reset_cause *rc, pbl_reset_cause_t *causes) {
  uint32_t reason = pbl_readl(prv_base(rc) + SYSCTRL_RESET_REASON);

  *causes = 0U;
  if ((reason & RESET_REASON_POR) != 0U) {
    *causes |= PBL_RESET_CAUSE_POWER_ON;
  }
  if ((reason & RESET_REASON_SOFT) != 0U) {
    *causes |= PBL_RESET_CAUSE_SOFTWARE;
  }
  if ((reason & RESET_REASON_WDOG) != 0U) {
    *causes |= PBL_RESET_CAUSE_WATCHDOG;
  }

  return 0;
}

static int prv_clear(const struct pbl_reset_cause *rc) {
  uintptr_t latch = prv_base(rc) + SYSCTRL_RESET_REASON;

  // Write 1 to clear
  pbl_writel(pbl_readl(latch), latch);

  return 0;
}

const struct pbl_reset_cause_ops pbl_reset_cause_qemu_ops = {
  .read = prv_read,
  .clear = prv_clear,
};

#include PBL_DT_INSTANCES(qemu_pebble_sysctrl)
