/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "lpsys.h"

#include <pbl/devicetree/regs.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>

#include <hardware/sf32lb58_hpsys_aon.h>
#include <hardware/sf32lb58_lpsys_aon.h>
#include <hardware/sf32lb58_lpsys_rcc.h>

#define ISSR           (PBL_DT_REG_HPSYS_AON + SF32LB58_HPSYS_AON_ISSR_OFFSET)
#define LPSYS_AON(reg) (PBL_DT_REG_LPSYS_AON + SF32LB58_LPSYS_AON_##reg##_OFFSET)
#define LPSYS_RCC(reg) (PBL_DT_REG_LPSYS_RCC + SF32LB58_LPSYS_RCC_##reg##_OFFSET)

// LPSYS sees the request after one LP clock cycle, the delay doubles it
#define WAKE_REQ_DELAY_US 230U
// Time for HPSYS to see LP_ACTIVE updated
#define WAKE_ACK_DELAY_US 30U

#define WAKE_COUNT_MAX 20U

static uint32_t s_wake_count;

static void prv_wait_active(void) {
  while ((pbl_readl(ISSR) & HPSYS_AON_ISSR_LP_ACTIVE) == 0U) {
  }
}

void soc_sf32lb_lpsys_wake(void) {
  bool first;

  pbl_irq_lock();
  PBL_ASSERTN(s_wake_count < WAKE_COUNT_MAX);
  first = s_wake_count++ == 0U;
  pbl_modifyl(0U, HPSYS_AON_ISSR_HP2LP_REQ, ISSR);
  pbl_irq_unlock();

  if (first) {
    pbl_busy_wait_us(WAKE_REQ_DELAY_US);
    prv_wait_active();
    pbl_busy_wait_us(WAKE_ACK_DELAY_US);
  }
  prv_wait_active();
}

void soc_sf32lb_lpsys_release(void) {
  pbl_irq_lock();
  PBL_ASSERTN(s_wake_count > 0U);
  if (--s_wake_count == 0U) {
    pbl_modifyl(HPSYS_AON_ISSR_HP2LP_REQ, 0U, ISSR);
  }
  pbl_irq_unlock();
}

void soc_sf32lb_lpsys_halt(void) {
  if ((pbl_readl(LPSYS_AON(PMR)) & LPSYS_AON_PMR_CPUWAIT) != 0U) {
    return;
  }

  pbl_modifyl(0U, LPSYS_AON_PMR_CPUWAIT, LPSYS_AON(PMR));

  // Not the other blocks: MPI5 and its pads, which the code runs through, are among them
  pbl_modifyl(0U, LPSYS_RCC_RSTR1_LCPU, LPSYS_RCC(RSTR1));
  pbl_modifyl(0U, LPSYS_RCC_RSTR2_MAC, LPSYS_RCC(RSTR2));
  while ((pbl_readl(LPSYS_RCC(RSTR2)) & LPSYS_RCC_RSTR2_MAC) == 0U) {
  }

  if ((pbl_readl(LPSYS_AON(SLP_CTRL)) & LPSYS_AON_SLP_CTRL_SLEEP_STATUS) != 0U) {
    pbl_modifyl(0U, LPSYS_AON_SLP_CTRL_WKUP_REQ, LPSYS_AON(SLP_CTRL));
    while ((pbl_readl(LPSYS_AON(SLP_CTRL)) & LPSYS_AON_SLP_CTRL_SLEEP_STATUS) != 0U) {
    }
  }

  pbl_modifyl(LPSYS_RCC_RSTR2_MAC, 0U, LPSYS_RCC(RSTR2));
  pbl_modifyl(LPSYS_RCC_RSTR1_LCPU, 0U, LPSYS_RCC(RSTR1));
}
