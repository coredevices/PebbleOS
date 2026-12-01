/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/arm_systick.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#define SYST_CSR_OFFSET 0x0U
#define SYST_RVR_OFFSET 0x4U
#define SYST_CVR_OFFSET 0x8U

// System control block registers, architectural
#define ICSR  0xE000ED04UL
#define SHPR3 0xE000ED20UL

#define SYST_CSR_ENABLE    PBL_BIT(0)
#define SYST_CSR_TICKINT   PBL_BIT(1)
#define SYST_CSR_CLKSOURCE PBL_BIT(2)

#define ICSR_PENDSTCLR PBL_BIT(25)

#define SHPR3_PRI_15_SHIFT 24U
#define SHPR3_PRI_15_MASK  PBL_GENMASK(31, 24)

static void prv_stop(const struct pbl_timer_arm_systick *systick) {
  pbl_writel(0U, systick->base + SYST_CSR_OFFSET);
  pbl_writel(ICSR_PENDSTCLR, ICSR);
}

static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_arm_systick *systick =
      PBL_CONTAINER_OF(ce, const struct pbl_timer_arm_systick, ce);

  prv_stop(systick);
  pbl_writel(delta - 1U, systick->base + SYST_RVR_OFFSET);
  pbl_writel(0U, systick->base + SYST_CVR_OFFSET);
  pbl_writel(SYST_CSR_ENABLE | SYST_CSR_TICKINT | SYST_CSR_CLKSOURCE,
             systick->base + SYST_CSR_OFFSET);
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  prv_stop(PBL_CONTAINER_OF(ce, const struct pbl_timer_arm_systick, ce));
}

const struct pbl_clockevent_ops pbl_timer_arm_systick_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

void pbl_timer_arm_systick_isr(const struct pbl_timer_arm_systick *systick) {
  // Reloaded and still counting: one shot only.
  pbl_writel(0U, systick->base + SYST_CSR_OFFSET);
  pbl_clockevent_handler(&systick->ce);
}

int pbl_timer_arm_systick_init(const struct pbl_device *dev) {
  const struct pbl_timer_arm_systick *systick =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_arm_systick, ce.dev);

  prv_stop(systick);
  pbl_modifyl(SHPR3_PRI_15_MASK,
              (uint32_t)ARCH_IRQ_PRIO_HW(CONFIG_TIMER_ARM_SYSTICK_IRQ_PRIO) << SHPR3_PRI_15_SHIFT,
              SHPR3);
  pbl_clockevent_set_hz(&systick->ce, systick->rate_hz);

  return 0;
}

#include PBL_DT_INSTANCES(arm_armv7m_systick)
