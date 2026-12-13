/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree/idle_states.h>
#include <pbl/devicetree/regs.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/soc/st/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/size.h>

#include <hardware/stm32f4_pwr.h>
#include <hardware/stm32f4_rcc.h>

#define RCC(reg) (PBL_DT_REG_RCC + STM32F4_RCC_##reg##_OFFSET)
#define PWR(reg) (PBL_DT_REG_PWRCFG + STM32F4_PWR_##reg##_OFFSET)

// The HSE crystal starts within a few milliseconds, the PLLs within a few hundred microseconds
#define OSC_TIMEOUT_US 100000U

#ifdef CONFIG_RTC_STM32_TIMER
// What Stop turns off and the CPU turns back on: the HSE and the PLLs
#define RCC_CR_STOP_OFF (RCC_CR_HSEON | RCC_CR_PLLON | RCC_CR_PLLI2SON | RCC_CR_PLLSAION)

static void prv_on(uint32_t on, uint32_t rdy) {
  pbl_modifyl(0U, on, RCC(CR));
  (void)PBL_POLL_BUSY_US((pbl_readl(RCC(CR)) & rdy) == rdy, 1U, OSC_TIMEOUT_US);
}

// Back from Stop the CPU runs on the HSI: the oscillators and PLLs that ran come back, then the
// system clock
static void prv_clocks_restore(uint32_t cr, uint32_t sw) {
  uint32_t rdy = 0U;

  if ((cr & RCC_CR_HSEON) != 0U) {
    prv_on(RCC_CR_HSEON, RCC_CR_HSERDY);
  }

  if ((cr & RCC_CR_PLLON) != 0U) {
    rdy |= RCC_CR_PLLRDY;
  }
  if ((cr & RCC_CR_PLLI2SON) != 0U) {
    rdy |= RCC_CR_PLLI2SRDY;
  }
  if ((cr & RCC_CR_PLLSAION) != 0U) {
    rdy |= RCC_CR_PLLSAIRDY;
  }
  prv_on(cr & (RCC_CR_PLLON | RCC_CR_PLLI2SON | RCC_CR_PLLSAION), rdy);

  pbl_modifyl(RCC_CFGR_SW_MASK, PBL_FIELD_PREP(RCC_CFGR_SW_MASK, sw), RCC(CFGR));
  while (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, pbl_readl(RCC(CFGR))) != sw) {
  }
}

// The regulator and the flash go to low power
static void prv_enter_stop(void) {
  uint32_t cr = pbl_readl(RCC(CR)) & RCC_CR_STOP_OFF;
  uint32_t sw = PBL_FIELD_GET(RCC_CFGR_SW_MASK, pbl_readl(RCC(CFGR)));

  pbl_modifyl(PWR_CR_PDDS, PWR_CR_LPDS | PWR_CR_FPDS, PWR(CR));

  pbl_cpu_idle_deep();

  prv_clocks_restore(cr, sw);
}
#endif

const struct pbl_idle_state pbl_soc_idle_states[] = {
  [SOC_STM32_IDLE_WFI] = {.name = "wfi", .min_ticks = 1, .exit_ticks = 0, .enter = pbl_cpu_idle},
#ifdef CONFIG_RTC_STM32_TIMER
  [SOC_STM32_IDLE_STOP] = {
    .name = "stop",
    .min_ticks = PBL_US_TO_TICKS_CEIL(PBL_DT_IDLE_STATE_STOP_MIN_RESIDENCY_US),
    .exit_ticks = PBL_US_TO_TICKS_CEIL(PBL_DT_IDLE_STATE_STOP_EXIT_LATENCY_US),
    .enter = prv_enter_stop,
  },
#endif
};
const size_t pbl_soc_num_idle_states = PBL_ARRAY_SIZE(pbl_soc_idle_states);
