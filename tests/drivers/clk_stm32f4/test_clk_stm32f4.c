/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#include "../../../drivers/clk/stm32f4.c"

#include <stdint.h>
#include <string.h>

#include <clar.h>
#include <dt-bindings/mfd/stm32f4-rcc.h>

#define RCC_BASE  0x40023800U
#define PWR_CR    0x40007000U
#define ACR       (STM32F4_FLASH_IF_BASE + STM32F4_FLASH_ACR_OFFSET)
#define RCC(name) (RCC_BASE + STM32F4_RCC_##name##_OFFSET)
#define APB1ENR   (RCC_BASE + STM32F4_RCC_ENR_OFFSET(4))
#define PLLI2SRDY PBL_BIT(27)

#define MAX_WRITES 64

struct reg {
  uintptr_t addr;
  uint32_t val;
};

struct write {
  uintptr_t addr;
  uint32_t val;
  uint32_t cr;
  uint32_t cfgr;
  uint32_t acr;
  uint32_t pwr_cr;
};

static struct reg s_regs[] = {
  {RCC(CR)},         {RCC(PLLCFGR)}, {RCC(CFGR)}, {RCC(CIR)}, {APB1ENR},
  {RCC(PLLI2SCFGR)}, {RCC(DCKCFGR)}, {ACR},       {PWR_CR},
};

static struct write s_writes[MAX_WRITES];
static int s_num_writes;
static uint32_t s_pll_lock_reads;
static uint32_t s_cycles_per_sec;

static struct reg *prv_reg(uintptr_t addr) {
  for (size_t i = 0; i < sizeof(s_regs) / sizeof(s_regs[0]); i++) {
    if (s_regs[i].addr == addr) {
      return &s_regs[i];
    }
  }
  cl_fail("unexpected register");
  return nullptr;
}

static uint32_t prv_get(uintptr_t addr) {
  return prv_reg(addr)->val;
}

static void prv_set(uintptr_t addr, uint32_t val) {
  prv_reg(addr)->val = val;
}

uint32_t fake_mmio_readl(uintptr_t addr) {
  struct reg *reg = prv_reg(addr);

  if (addr == RCC(CR) && s_pll_lock_reads > 0U && --s_pll_lock_reads == 0U) {
    reg->val |= STM32F4_RCC_CR_PLLRDY;
  }

  return reg->val;
}

void fake_mmio_writel(uint32_t val, uintptr_t addr) {
  struct reg *reg = prv_reg(addr);

  cl_assert(s_num_writes < MAX_WRITES);
  s_writes[s_num_writes++] = (struct write){
    .addr = addr,
    .val = val,
    .cr = prv_get(RCC(CR)),
    .cfgr = prv_get(RCC(CFGR)),
    .acr = prv_get(ACR),
    .pwr_cr = prv_get(PWR_CR),
  };

  if (addr == RCC(CR)) {
    if ((val & STM32F4_RCC_CR_PLLON) == 0U) {
      s_pll_lock_reads = 0U;
      val &= ~STM32F4_RCC_CR_PLLRDY;
    } else if ((reg->val & STM32F4_RCC_CR_PLLON) == 0U) {
      s_pll_lock_reads = 3U;
      val &= ~STM32F4_RCC_CR_PLLRDY;
    } else {
      val = (val & ~STM32F4_RCC_CR_PLLRDY) | (reg->val & STM32F4_RCC_CR_PLLRDY);
    }
    val = (val & STM32F4_RCC_CR_PLLI2SON) != 0U ? val | PLLI2SRDY : val & ~PLLI2SRDY;
    val = (val & STM32F4_RCC_CR_HSION) != 0U ? val | STM32F4_RCC_CR_HSIRDY
                                             : val & ~STM32F4_RCC_CR_HSIRDY;
  } else if (addr == RCC(CFGR)) {
    val = (val & ~STM32F4_RCC_CFGR_SWS_MASK) |
          PBL_FIELD_PREP(STM32F4_RCC_CFGR_SWS_MASK, PBL_FIELD_GET(STM32F4_RCC_CFGR_SW_MASK, val));
  }
  reg->val = val;
}

void pbl_irq_lock(void) {
}

void pbl_irq_unlock(void) {
}

void pbl_cycles_per_sec_set(uint32_t hz) {
  s_cycles_per_sec = hz;
}

#define PPRE_DIV2 4U
#define PPRE_DIV4 5U
#define PPRE_DIV8 6U

static uint32_t prv_rate_of(uint32_t type, uint32_t index) {
  const struct pbl_clk clk = PBL_CLK(&dt_rcc, STM32F4_CLK_ID(type, index));
  uint64_t rate_mhz = 0U;

  cl_assert_equal_i(pbl_clk_get_rate(&clk, &rate_mhz), 0);
  cl_assert_equal_i(rate_mhz % 1000U, 0);
  return (uint32_t)(rate_mhz / 1000U);
}

static uint32_t prv_rate(uint32_t index) {
  return prv_rate_of(0U, index);
}

static void prv_set_apb(uint32_t ppre1, uint32_t ppre2) {
  prv_set(RCC(CFGR), PBL_FIELD_PREP(STM32F4_RCC_CFGR_SWS_MASK, STM32F4_RCC_CFGR_SWS_PLL) |
                         PBL_FIELD_PREP(STM32F4_RCC_CFGR_PPRE1_MASK, ppre1) |
                         PBL_FIELD_PREP(STM32F4_RCC_CFGR_PPRE2_MASK, ppre2));
}

static int prv_first_write(uintptr_t addr, uint32_t mask, uint32_t val) {
  for (int i = 0; i < s_num_writes; i++) {
    if (s_writes[i].addr == addr && (s_writes[i].val & mask) == val) {
      return i;
    }
  }
  return -1;
}

void test_clk_stm32f4__initialize(void) {
  prv_set(RCC(CR), 0x00000083U);
  prv_set(RCC(PLLCFGR), 0x24003010U);
  prv_set(RCC(CFGR), 0U);
  prv_set(RCC(CIR), 0U);
  prv_set(APB1ENR, 0U);
  prv_set(RCC(PLLI2SCFGR), 0x24003000U);
  prv_set(RCC(DCKCFGR), 0U);
  prv_set(ACR, 0U);
  prv_set(PWR_CR, 0U);
  s_num_writes = 0;
  s_pll_lock_reads = 0U;
  s_cycles_per_sec = 16000000U;

  *dt_rcc.dev.state = (struct pbl_device_state){};
  memset(dt_rcc_clk_use_counts, 0, sizeof(dt_rcc_clk_use_counts));
  s_sys_on_pll = false;
  cl_assert_equal_i(pbl_device_init(&dt_rcc.dev), 0);
}

void test_clk_stm32f4__the_tree_ends_as_the_reference(void) {
  cl_assert_equal_i(prv_get(RCC(PLLCFGR)), 0x04003010);
  cl_assert_equal_i(prv_get(RCC(CFGR)), 0x0000940a);
  cl_assert_equal_i(prv_get(RCC(PLLI2SCFGR)), 0x50004000);
  cl_assert_equal_i(prv_get(ACR), 0x00000604);
  cl_assert_equal_i(prv_get(PWR_CR), 0x0000c000);
  cl_assert_equal_i(prv_get(APB1ENR), 0x10000000);
  cl_assert_equal_i(prv_get(RCC(CR)), 0x03000083);
  cl_assert_equal_i(prv_get(RCC(CIR)), 0);
  cl_assert_equal_i(s_cycles_per_sec, 96000000);
}

void test_clk_stm32f4__the_switch_comes_after_the_lock_the_latency_and_the_dividers(void) {
  int sw = prv_first_write(RCC(CFGR), STM32F4_RCC_CFGR_SW_MASK, STM32F4_RCC_CFGR_SWS_PLL);
  int pllon = prv_first_write(RCC(CR), STM32F4_RCC_CR_PLLON, STM32F4_RCC_CR_PLLON);
  int acr = prv_first_write(ACR, 0xffffffffU, 0x00000604U);
  int vos = prv_first_write(PWR_CR, STM32F4_PWR_CR_VOS_MASK, STM32F4_PWR_CR_VOS_MASK);

  cl_assert(sw >= 0 && pllon >= 0 && acr >= 0 && vos >= 0);
  cl_assert(vos < pllon);
  cl_assert(pllon < sw);
  cl_assert(acr < sw);
  cl_assert((s_writes[sw].cr & STM32F4_RCC_CR_PLLRDY) != 0U);
  cl_assert_equal_i(s_writes[sw].acr, 0x00000604);
  cl_assert_equal_i(s_writes[sw].cfgr & 0x0000fcf0U, 0x00009400);
  cl_assert_equal_i(s_writes[sw].pwr_cr & STM32F4_PWR_CR_VOS_MASK, STM32F4_PWR_CR_VOS_MASK);
}

void test_clk_stm32f4__the_plls_are_written_only_while_off_and_plli2s_stays_off(void) {
  for (int i = 0; i < s_num_writes; i++) {
    if (s_writes[i].addr == RCC(PLLCFGR)) {
      cl_assert((s_writes[i].cr & STM32F4_RCC_CR_PLLON) == 0U);
    }
    if (s_writes[i].addr == RCC(PLLI2SCFGR)) {
      cl_assert((s_writes[i].cr & STM32F4_RCC_CR_PLLI2SON) == 0U);
    }
    if (s_writes[i].addr == RCC(CR)) {
      cl_assert((s_writes[i].val & STM32F4_RCC_CR_PLLI2SON) == 0U);
    }
  }
}

void test_clk_stm32f4__the_class_reports_the_reference_rates(void) {
  cl_assert_equal_i(prv_rate_of(1U, CLK_SYSCLK), 96000000);
  cl_assert_equal_i(prv_rate_of(1U, CLK_HCLK), 96000000);
  cl_assert_equal_i(prv_rate_of(1U, CLK_PCLK1), 24000000);
  cl_assert_equal_i(prv_rate_of(1U, CLK_PCLK2), 48000000);
  cl_assert_equal_i(prv_rate_of(1U, CLK_TIMCLK1), 48000000);
  cl_assert_equal_i(prv_rate_of(1U, CLK_TIMCLK2), 96000000);
  cl_assert_equal_i(prv_rate_of(1U, CLK_PLL_Q), 48000000);
  cl_assert_equal_i(prv_rate_of(1U, CLK_I2S), 51200000);
  cl_assert_equal_i(prv_rate(STM32F4_AHB1_CLOCK(GPIOA)), 96000000);
  cl_assert_equal_i(prv_rate(STM32F4_AHB2_CLOCK(RNG)), 96000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(UART3)), 24000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB2_CLOCK(USART1)), 48000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(I2C1)), 24000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB2_CLOCK(SPI1)), 48000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(SPI2)), 24000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(TIM12)), 48000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB2_CLOCK(TIM10)), 96000000);
}

void test_clk_stm32f4__a_gate_runs_at_its_bus(void) {
  cl_assert_equal_i(prv_rate(STM32F4_AHB1_CLOCK(GPIOA)), 96000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(UART2)), 24000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB2_CLOCK(SPI1)), 48000000);
}

void test_clk_stm32f4__a_timer_runs_at_twice_a_divided_bus(void) {
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(TIM4)), 48000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(TIM12)), 48000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB2_CLOCK(TIM1)), 96000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB2_CLOCK(TIM9)), 96000000);
}

void test_clk_stm32f4__a_timer_runs_at_an_undivided_bus(void) {
  prv_set_apb(0U, 0U);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(TIM4)), 96000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB2_CLOCK(TIM1)), 96000000);
}

void test_clk_stm32f4__a_timer_with_timpre_runs_at_four_times_its_bus_up_to_hclk(void) {
  prv_set(RCC(DCKCFGR), STM32F4_RCC_DCKCFGR_TIMPRE);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(TIM4)), 96000000);

  prv_set_apb(PPRE_DIV8, PPRE_DIV2);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(TIM4)), 48000000);
  cl_assert_equal_i(prv_rate(STM32F4_APB1_CLOCK(UART2)), 12000000);
}
