/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/soc/st/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/size.h>

#ifdef CONFIG_RAM
#include <pbl/drivers/ram.h>
#include <pbl/kernel/fatal.h>
#endif

#include <pbl/devicetree/idle_states.h>
#include <pbl/devicetree/regs.h>

#include <hardware/stm32h7_pwr.h>
#include <hardware/stm32h7_rcc.h>

#ifdef CONFIG_SOC_STM32H7_CM4_MBOX
#include "cm4.h"
#endif

#define RCC(reg) (PBL_DT_REG_RCC + STM32H7_RCC_##reg##_OFFSET)
#define PWR(reg) (PBL_DT_REG_PWR + STM32H7_PWR_##reg##_OFFSET)

// The HSE crystal starts within a few milliseconds, the PLLs within a few hundred microseconds
#define OSC_TIMEOUT_US 100000U

#ifndef CONFIG_CPU_CORTEX_M4
// What Stop turns off and the CPU turns back on: the HSE, the HSI48 and the PLLs
#define RCC_CR_STOP_OFF \
  (RCC_CR_HSEON | RCC_CR_HSI48ON | RCC_CR_PLLON(0U) | RCC_CR_PLLON(1U) | RCC_CR_PLLON(2U))

static void prv_on(uint32_t on, uint32_t rdy) {
  pbl_modifyl(0U, on, RCC(CR));
  (void)PBL_POLL_BUSY_US((pbl_readl(RCC(CR)) & rdy) == rdy, 1U, OSC_TIMEOUT_US);
}

// Back from Stop the CPU runs on the HSI: the oscillators and PLLs that ran come back, then the
// system clock, once the core supply is back at its level. Those still running are left as they
// are.
static void prv_clocks_restore(uint32_t cr, uint32_t sw, uint32_t vos) {
  uint32_t rdy = 0U;

  // System Stop leaves the core supply at VOS3
  pbl_modifyl(PWR_D3CR_VOS_MASK, vos, PWR(D3CR));

  if ((cr & RCC_CR_HSEON) != 0U) {
    prv_on(RCC_CR_HSEON, RCC_CR_HSERDY);
  }

  if ((cr & RCC_CR_HSI48ON) != 0U) {
    rdy |= RCC_CR_HSI48RDY;
  }
  for (uint32_t pll = 0U; pll < 3U; pll++) {
    if ((cr & RCC_CR_PLLON(pll)) != 0U) {
      rdy |= RCC_CR_PLLRDY(pll);
    }
  }
  prv_on(cr & (RCC_CR_HSI48ON | RCC_CR_PLLON(0U) | RCC_CR_PLLON(1U) | RCC_CR_PLLON(2U)), rdy);

  (void)PBL_POLL_BUSY_US((pbl_readl(PWR(D3CR)) & PWR_D3CR_VOSRDY) != 0U, 1U, OSC_TIMEOUT_US);

  pbl_modifyl(RCC_CFGR_SW_MASK, PBL_FIELD_PREP(RCC_CFGR_SW_MASK, sw), RCC(CFGR));
  while (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR))) != sw) {
  }
}

#endif

#ifdef CONFIG_CPU_CORTEX_M4
static void prv_clocks_wait(uint32_t sws) {
  if (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR))) == sws) {
    return;
  }

#ifdef CONFIG_SOC_STM32H7_CM4_MBOX
  pbl_soc_stm32h7_cm4_clocks_request();
#endif
  (void)PBL_POLL_BUSY_US(PBL_FIELD_GET(RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR))) == sws, 1U,
                         OSC_TIMEOUT_US);
}
#endif

static void prv_enter_stop(void) {
#ifdef CONFIG_CPU_CORTEX_M4
  // What the system runs on: Stop is only entered with the clock tree up
  uint32_t sws = PBL_FIELD_GET(RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR)));
#else
  uint32_t cr = pbl_readl(RCC(CR)) & RCC_CR_STOP_OFF;
  uint32_t sw = PBL_FIELD_GET(RCC_CFGR_SW_MASK, pbl_readl(RCC(CFGR)));
  uint32_t vos = pbl_readl(PWR(D3CR)) & PWR_D3CR_VOS_MASK;
#endif
#ifdef CONFIG_RAM
  int ret;
#endif

#ifdef CONFIG_RAM
  if (pbl_ram_suspend(EXTRAM) != 0) {
    pbl_cpu_idle();
    return;
  }
#endif

  // A domain goes to Standby only when every core asks for it: the Cortex-M7 asks for Stop, but
  // when powering off, and the Cortex-M4 leaves the choice to it. The regulator and the flash go
  // to low power.
#ifdef CONFIG_CPU_CORTEX_M4
  pbl_modifyl(PWR_CPUCR_RUN_D3, PWR_CPUCR_PDDS_D1 | PWR_CPUCR_PDDS_D2 | PWR_CPUCR_PDDS_D3,
              PWR(CORECR));
#else
  pbl_modifyl(PWR_CPUCR_PDDS_D1 | PWR_CPUCR_PDDS_D2 | PWR_CPUCR_PDDS_D3 | PWR_CPUCR_RUN_D3, 0U,
              PWR(CORECR));
#endif
  pbl_modifyl(0U, PWR_CR1_LPDS | PWR_CR1_FLPS, PWR(CR1));

  pbl_cpu_idle_deep();

  // The system leaves Stop on the HSI, and the clock tree is the Cortex-M7's: it brings it back,
  // woken by the Cortex-M4 when only that one woke
#ifdef CONFIG_CPU_CORTEX_M4
  prv_clocks_wait(sws);
#else
  prv_clocks_restore(cr, sw, vos);
#endif

#ifdef CONFIG_RAM
  ret = pbl_ram_resume(EXTRAM);
  if (ret != 0) {
    pbl_panic("external RAM lost in Stop (%d)", ret);
  }
#endif
}

const struct pbl_idle_state pbl_soc_idle_states[] = {
  [SOC_STM32_IDLE_WFI] = {.name = "wfi", .min_ticks = 1, .exit_ticks = 0, .enter = pbl_cpu_idle},
#ifdef CONFIG_TIMER_STM32_LPTIM
  [SOC_STM32_IDLE_STOP] = {
    .name = "stop",
    .min_ticks = PBL_US_TO_TICKS_CEIL(PBL_DT_IDLE_STATE_STOP_MIN_RESIDENCY_US),
    .exit_ticks = PBL_US_TO_TICKS_CEIL(PBL_DT_IDLE_STATE_STOP_EXIT_LATENCY_US),
    .enter = prv_enter_stop,
  },
#endif
};
const size_t pbl_soc_num_idle_states = PBL_ARRAY_SIZE(pbl_soc_idle_states);
