/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/riscv_mtimer.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

// Of the first hart, in 64 bits, low word first
#define MTIMECMP_OFFSET 0x4000U
#define MTIME_OFFSET    0xbff8U

// Never below the timer while it is being written
static void prv_set(const struct pbl_timer_riscv_mtimer *mtimer, uint64_t cmp) {
  pbl_writel(UINT32_MAX, mtimer->base + MTIMECMP_OFFSET + 4U);
  pbl_writel((uint32_t)cmp, mtimer->base + MTIMECMP_OFFSET);
  pbl_writel((uint32_t)(cmp >> 32), mtimer->base + MTIMECMP_OFFSET + 4U);
}

static uint64_t prv_now(const struct pbl_timer_riscv_mtimer *mtimer) {
  uint32_t hi;
  uint32_t lo;

  do {
    hi = pbl_readl(mtimer->base + MTIME_OFFSET + 4U);
    lo = pbl_readl(mtimer->base + MTIME_OFFSET);
  } while (hi != pbl_readl(mtimer->base + MTIME_OFFSET + 4U));

  return ((uint64_t)hi << 32) | lo;
}

static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_riscv_mtimer *mtimer =
      PBL_CONTAINER_OF(ce, const struct pbl_timer_riscv_mtimer, ce);

  prv_set(mtimer, prv_now(mtimer) + delta);
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  prv_set(PBL_CONTAINER_OF(ce, const struct pbl_timer_riscv_mtimer, ce), UINT64_MAX);
}

const struct pbl_clockevent_ops pbl_timer_riscv_mtimer_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

void pbl_timer_riscv_mtimer_isr(const struct pbl_timer_riscv_mtimer *mtimer) {
  // Pending for as long as the timer is past the compare value
  prv_set(mtimer, UINT64_MAX);
  pbl_clockevent_handler(&mtimer->ce);
}

int pbl_timer_riscv_mtimer_init(const struct pbl_device *dev) {
  const struct pbl_timer_riscv_mtimer *mtimer =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_riscv_mtimer, ce.dev);

  prv_set(mtimer, UINT64_MAX);
  pbl_clockevent_set_hz(&mtimer->ce, mtimer->rate_hz);
  pbl_irq_enable(ARCH_IRQ_MTIMER);

  return 0;
}

#include PBL_DT_INSTANCES(sifive_clint0)
