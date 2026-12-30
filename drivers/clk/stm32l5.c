/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/stm32l5.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <hardware/stm32l5_pwr.h>
#include <hardware/stm32l5_rcc.h>

// The system clock goes to PLL R once the PLL starts
static bool s_sys_on_pll;

#define CLK(ctrl, id) ((struct pbl_clk)PBL_CLK(ctrl, id))

#define MHZ(n) ((uint64_t)(n) * 1000000ULL * PBL_MILLIHZ_PER_HZ)

// The HSE crystal starts within a few milliseconds, the PLL within a few hundred microseconds
#define HSERDY_TIMEOUT_US 100000U
#define PLLRDY_TIMEOUT_US 10000U
// The other RC oscillators start within tens of microseconds, the LSE crystal within 2 s
#define OSCRDY_TIMEOUT_US 1000U
#define LSERDY_TIMEOUT_US 2000000U
// The regulator settles in its range within tens of microseconds
#define VOSRDY_TIMEOUT_US 1000U

static const uint32_t s_msi_hz[] = STM32L5_MSI_RANGES_HZ;

// Maximum in range 0, of the system clock and of the bus clocks
#define SYS_MAX_MHZ MHZ(110)
// HCLK crosses this rate halved, for 1 us
#define HCLK_STEP_MHZ MHZ(80)

// PLL input and VCO limits
#define PLL_REF_MIN_HZ 4000000U
#define PLL_REF_MAX_HZ 16000000U
#define PLL_VCO_MIN_HZ 64000000U
#define PLL_VCO_MAX_HZ 344000000U
#define PLL_DIVM_MAX   16U
#define PLL_DIVN_MIN   8U
#define PLL_DIVN_MAX   86U
#define PLL_DIVP_MIN   2U
#define PLL_DIVP_MAX   31U
#define PLL_DIVQR_MAX  8U

// The RTC on the HSE takes it divided by 32
#define RTC_HSE_DIV 32U

// Kernel clock selections, and the parent each value of their field selects: BUS for the bus
// clock of the peripheral, NONE for a reserved value
enum kernel {
  KERNEL_NONE,
  KERNEL_USART,
  KERNEL_I2C,
  KERNEL_LPTIM,
  KERNEL_OSPI,
  KERNEL_CLK48,
  KERNEL_FDCAN,
  KERNEL_SDMMC,
  KERNEL_SAI,
  KERNEL_DFSDM,
};

#define BUS  0xffU
#define NONE 0xfeU
// The 48 MHz clock, as the CLK48 selection of the RNG gives it
#define CLK48 0xfdU

static const uint8_t s_kernel_parents[][8] = {
  [KERNEL_USART] = {BUS, STM32L5_CLK_SYS, STM32L5_CLK_HSI16, STM32L5_CLK_LSE},
  [KERNEL_I2C] = {BUS, STM32L5_CLK_SYS, STM32L5_CLK_HSI16, NONE},
  [KERNEL_LPTIM] = {BUS, STM32L5_CLK_LSI, STM32L5_CLK_HSI16, STM32L5_CLK_LSE},
  [KERNEL_OSPI] = {STM32L5_CLK_SYS, STM32L5_CLK_MSI, STM32L5_CLK_PLL_Q, NONE},
  [KERNEL_CLK48] = {STM32L5_CLK_HSI48, NONE, STM32L5_CLK_PLL_Q, STM32L5_CLK_MSI},
  [KERNEL_FDCAN] = {STM32L5_CLK_HSE, STM32L5_CLK_PLL_Q, NONE, NONE},
  // A one-bit field, the bit above it reserved
  [KERNEL_SDMMC] = {CLK48, STM32L5_CLK_PLL_P, NONE, NONE},
  [KERNEL_SAI] =
      {STM32L5_CLK_PLLSAI1_P, NONE, STM32L5_CLK_PLL_P, NONE, STM32L5_CLK_HSI16, NONE, NONE, NONE},
  [KERNEL_DFSDM] = {BUS, STM32L5_CLK_SYS},
};

// Width of the selection field of each kernel clock, two bits unless given
static const uint8_t s_kernel_bits[] = {
  [KERNEL_SAI] = 3U,
  [KERNEL_DFSDM] = 1U,
};

// An enable bit of a peripheral clock on a bus, HCLK, PCLK1 or PCLK2, with the field of its kernel
// clock selection, in CCIPR1 or CCIPR2, if it has one
struct gate {
  uint8_t reg;
  uint8_t bit : 5;
  uint8_t bus : 2;
  // A timer, which runs at twice its APB clock when that one is divided
  uint8_t timer : 1;
  uint8_t kernel : 4;
  uint8_t ccipr2 : 1;
  uint8_t sel_shift : 5;
};

static uint32_t prv_kernel_mask(const struct gate *gate) {
  const uint32_t bits = (gate->kernel < sizeof(s_kernel_bits) && s_kernel_bits[gate->kernel] != 0U)
                            ? s_kernel_bits[gate->kernel]
                            : 2U;

  return PBL_GENMASK(bits - 1U, 0U);
}

// The gated clocks follow the others
#define FIRST_GATE STM32L5_CLK_DMA1

#define GATE(_reg, _bit, _bus) \
  {.reg = STM32L5_RCC_##_reg##_OFFSET, .bit = (_bit), .bus = STM32L5_CLK_##_bus - STM32L5_CLK_HCLK}

#define GATE_TIMER(_reg, _bit, _bus)             \
  {.reg = STM32L5_RCC_##_reg##_OFFSET,           \
   .bit = (_bit),                                \
   .bus = STM32L5_CLK_##_bus - STM32L5_CLK_HCLK, \
   .timer = 1U}

#define GATE_KERNEL(_reg, _bit, _bus, _kernel, _sel_reg, _sel_mask)        \
  {.reg = STM32L5_RCC_##_reg##_OFFSET,                                     \
   .bit = (_bit),                                                          \
   .bus = STM32L5_CLK_##_bus - STM32L5_CLK_HCLK,                           \
   .kernel = KERNEL_##_kernel,                                             \
   .ccipr2 = STM32L5_RCC_##_sel_reg##_OFFSET == STM32L5_RCC_CCIPR2_OFFSET, \
   .sel_shift = PBL_CTZ(RCC_##_sel_reg##_##_sel_mask)}

static const struct gate s_gates[PBL_CLK_STM32L5_NUM_CLKS - FIRST_GATE] = {
  [STM32L5_CLK_DMA1 - FIRST_GATE] = GATE(AHB1ENR, 0, HCLK),
  [STM32L5_CLK_DMA2 - FIRST_GATE] = GATE(AHB1ENR, 1, HCLK),
  [STM32L5_CLK_DMAMUX1 - FIRST_GATE] = GATE(AHB1ENR, 2, HCLK),
  [STM32L5_CLK_FLASH - FIRST_GATE] = GATE(AHB1ENR, 8, HCLK),
  [STM32L5_CLK_CRC - FIRST_GATE] = GATE(AHB1ENR, 12, HCLK),
  [STM32L5_CLK_TSC - FIRST_GATE] = GATE(AHB1ENR, 16, HCLK),
  [STM32L5_CLK_GTZC - FIRST_GATE] = GATE(AHB1ENR, 22, HCLK),
  [STM32L5_CLK_GPIOA - FIRST_GATE] = GATE(AHB2ENR, 0, HCLK),
  [STM32L5_CLK_GPIOB - FIRST_GATE] = GATE(AHB2ENR, 1, HCLK),
  [STM32L5_CLK_GPIOC - FIRST_GATE] = GATE(AHB2ENR, 2, HCLK),
  [STM32L5_CLK_GPIOD - FIRST_GATE] = GATE(AHB2ENR, 3, HCLK),
  [STM32L5_CLK_GPIOE - FIRST_GATE] = GATE(AHB2ENR, 4, HCLK),
  [STM32L5_CLK_GPIOF - FIRST_GATE] = GATE(AHB2ENR, 5, HCLK),
  [STM32L5_CLK_GPIOG - FIRST_GATE] = GATE(AHB2ENR, 6, HCLK),
  [STM32L5_CLK_GPIOH - FIRST_GATE] = GATE(AHB2ENR, 7, HCLK),
  [STM32L5_CLK_ADC - FIRST_GATE] = GATE(AHB2ENR, 13, HCLK),
  [STM32L5_CLK_AES - FIRST_GATE] = GATE(AHB2ENR, 16, HCLK),
  [STM32L5_CLK_HASH - FIRST_GATE] = GATE(AHB2ENR, 17, HCLK),
  [STM32L5_CLK_RNG - FIRST_GATE] = GATE_KERNEL(AHB2ENR, 18, HCLK, CLK48, CCIPR1, CLK48SEL_MASK),
  [STM32L5_CLK_PKA - FIRST_GATE] = GATE(AHB2ENR, 19, HCLK),
  [STM32L5_CLK_OTFDEC1 - FIRST_GATE] = GATE(AHB2ENR, 21, HCLK),
  [STM32L5_CLK_SDMMC1 - FIRST_GATE] = GATE_KERNEL(AHB2ENR, 22, HCLK, SDMMC, CCIPR2, SDMMCSEL_MASK),
  [STM32L5_CLK_FMC - FIRST_GATE] = GATE(AHB3ENR, 0, HCLK),
  [STM32L5_CLK_OSPI1 - FIRST_GATE] = GATE_KERNEL(AHB3ENR, 8, HCLK, OSPI, CCIPR2, OSPISEL_MASK),
  [STM32L5_CLK_TIM2 - FIRST_GATE] = GATE_TIMER(APB1ENR1, 0, PCLK1),
  [STM32L5_CLK_TIM3 - FIRST_GATE] = GATE_TIMER(APB1ENR1, 1, PCLK1),
  [STM32L5_CLK_TIM4 - FIRST_GATE] = GATE_TIMER(APB1ENR1, 2, PCLK1),
  [STM32L5_CLK_TIM5 - FIRST_GATE] = GATE_TIMER(APB1ENR1, 3, PCLK1),
  [STM32L5_CLK_TIM6 - FIRST_GATE] = GATE_TIMER(APB1ENR1, 4, PCLK1),
  [STM32L5_CLK_TIM7 - FIRST_GATE] = GATE_TIMER(APB1ENR1, 5, PCLK1),
  [STM32L5_CLK_RTCAPB - FIRST_GATE] = GATE(APB1ENR1, 10, PCLK1),
  [STM32L5_CLK_WWDG - FIRST_GATE] = GATE(APB1ENR1, 11, PCLK1),
  [STM32L5_CLK_SPI2 - FIRST_GATE] = GATE(APB1ENR1, 14, PCLK1),
  [STM32L5_CLK_SPI3 - FIRST_GATE] = GATE(APB1ENR1, 15, PCLK1),
  [STM32L5_CLK_USART2 - FIRST_GATE] =
      GATE_KERNEL(APB1ENR1, 17, PCLK1, USART, CCIPR1, USART2SEL_MASK),
  [STM32L5_CLK_USART3 - FIRST_GATE] =
      GATE_KERNEL(APB1ENR1, 18, PCLK1, USART, CCIPR1, USART3SEL_MASK),
  [STM32L5_CLK_UART4 - FIRST_GATE] = GATE_KERNEL(APB1ENR1, 19, PCLK1, USART, CCIPR1, UART4SEL_MASK),
  [STM32L5_CLK_UART5 - FIRST_GATE] = GATE_KERNEL(APB1ENR1, 20, PCLK1, USART, CCIPR1, UART5SEL_MASK),
  [STM32L5_CLK_I2C1 - FIRST_GATE] = GATE_KERNEL(APB1ENR1, 21, PCLK1, I2C, CCIPR1, I2C1SEL_MASK),
  [STM32L5_CLK_I2C2 - FIRST_GATE] = GATE_KERNEL(APB1ENR1, 22, PCLK1, I2C, CCIPR1, I2C2SEL_MASK),
  [STM32L5_CLK_I2C3 - FIRST_GATE] = GATE_KERNEL(APB1ENR1, 23, PCLK1, I2C, CCIPR1, I2C3SEL_MASK),
  [STM32L5_CLK_CRS - FIRST_GATE] = GATE(APB1ENR1, 24, PCLK1),
  [STM32L5_CLK_PWR - FIRST_GATE] = GATE(APB1ENR1, 28, PCLK1),
  [STM32L5_CLK_DAC1 - FIRST_GATE] = GATE(APB1ENR1, 29, PCLK1),
  [STM32L5_CLK_OPAMP - FIRST_GATE] = GATE(APB1ENR1, 30, PCLK1),
  [STM32L5_CLK_LPTIM1 - FIRST_GATE] =
      GATE_KERNEL(APB1ENR1, 31, PCLK1, LPTIM, CCIPR1, LPTIM1SEL_MASK),
  [STM32L5_CLK_LPUART1 - FIRST_GATE] =
      GATE_KERNEL(APB1ENR2, 0, PCLK1, USART, CCIPR1, LPUART1SEL_MASK),
  [STM32L5_CLK_I2C4 - FIRST_GATE] = GATE_KERNEL(APB1ENR2, 1, PCLK1, I2C, CCIPR2, I2C4SEL_MASK),
  [STM32L5_CLK_LPTIM2 - FIRST_GATE] =
      GATE_KERNEL(APB1ENR2, 5, PCLK1, LPTIM, CCIPR1, LPTIM2SEL_MASK),
  [STM32L5_CLK_LPTIM3 - FIRST_GATE] =
      GATE_KERNEL(APB1ENR2, 6, PCLK1, LPTIM, CCIPR1, LPTIM3SEL_MASK),
  [STM32L5_CLK_FDCAN1 - FIRST_GATE] = GATE_KERNEL(APB1ENR2, 9, PCLK1, FDCAN, CCIPR1, FDCANSEL_MASK),
  [STM32L5_CLK_UCPD1 - FIRST_GATE] = GATE(APB1ENR2, 23, PCLK1),
  [STM32L5_CLK_SYSCFG - FIRST_GATE] = GATE(APB2ENR, 0, PCLK2),
  [STM32L5_CLK_TIM1 - FIRST_GATE] = GATE_TIMER(APB2ENR, 11, PCLK2),
  [STM32L5_CLK_SPI1 - FIRST_GATE] = GATE(APB2ENR, 12, PCLK2),
  [STM32L5_CLK_TIM8 - FIRST_GATE] = GATE_TIMER(APB2ENR, 13, PCLK2),
  [STM32L5_CLK_USART1 - FIRST_GATE] =
      GATE_KERNEL(APB2ENR, 14, PCLK2, USART, CCIPR1, USART1SEL_MASK),
  [STM32L5_CLK_TIM15 - FIRST_GATE] = GATE_TIMER(APB2ENR, 16, PCLK2),
  [STM32L5_CLK_TIM16 - FIRST_GATE] = GATE_TIMER(APB2ENR, 17, PCLK2),
  [STM32L5_CLK_TIM17 - FIRST_GATE] = GATE_TIMER(APB2ENR, 18, PCLK2),
  [STM32L5_CLK_SAI1 - FIRST_GATE] = GATE_KERNEL(APB2ENR, 21, PCLK2, SAI, CCIPR2, SAI1SEL_MASK),
  [STM32L5_CLK_DFSDM1 - FIRST_GATE] = GATE_KERNEL(APB2ENR, 24, PCLK2, DFSDM, CCIPR2, DFSDMSEL_MASK),
};

static const struct pbl_clk_stm32l5 *prv_rcc(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_stm32l5, ctrl);
}

static inline uint32_t prv_getreg(const struct pbl_clk_stm32l5 *rcc, uint32_t offset) {
  return pbl_readl(rcc->base + offset);
}

static inline void prv_modify(const struct pbl_clk_stm32l5 *rcc, uint32_t offset, uint32_t mask,
                              uint32_t value) {
  pbl_modifyl(mask, PBL_FIELD_PREP(mask, value), rcc->base + offset);
}

static const struct gate *prv_gate(uint32_t id) {
  if (id < FIRST_GATE || id >= PBL_CLK_STM32L5_NUM_CLKS || s_gates[id - FIRST_GATE].reg == 0U) {
    return nullptr;
  }

  return &s_gates[id - FIRST_GATE];
}

static uint32_t prv_bus(const struct gate *gate) {
  return STM32L5_CLK_HCLK + gate->bus;
}

static uintptr_t prv_sel_reg(const struct pbl_clk_controller *ctrl, const struct gate *gate) {
  return prv_rcc(ctrl)->base +
         (gate->ccipr2 != 0U ? STM32L5_RCC_CCIPR2_OFFSET : STM32L5_RCC_CCIPR1_OFFSET);
}

// HPRE: 0xxx divides by 1, 1000 to 1111 by 2 to 512, skipping 32
static uint32_t prv_ahb_div(uint32_t pre) {
  if ((pre & RCC_AHB_PRE_DIVIDED) == 0U) {
    return 1U;
  }

  pre &= ~RCC_AHB_PRE_DIVIDED;

  return 1U << (pre + (pre >= 4U ? 2U : 1U));
}

// PPRE: 0xx divides by 1, 100 to 111 by 2 to 16
static uint32_t prv_apb_div(uint32_t pre) {
  if ((pre & RCC_APB_PRE_DIVIDED) == 0U) {
    return 1U;
  }

  return 1U << ((pre & ~RCC_APB_PRE_DIVIDED) + 1U);
}

// The HPRE field of a division, or -EINVAL
static int prv_ahb_pre(uint32_t div) {
  static const uint16_t s_divs[] = {2, 4, 8, 16, 64, 128, 256, 512};

  if (div == 1U) {
    return 0;
  }
  for (uint32_t i = 0U; i < PBL_ARRAY_SIZE(s_divs); i++) {
    if (s_divs[i] == div) {
      return (int)(RCC_AHB_PRE_DIVIDED | i);
    }
  }

  return -EINVAL;
}

// The PPRE field of a division, or -EINVAL
static int prv_apb_pre(uint32_t div) {
  for (uint32_t i = 0U; i < 4U; i++) {
    if (div == (2U << i)) {
      return (int)(RCC_APB_PRE_DIVIDED | i);
    }
  }

  return div == 1U ? 0 : -EINVAL;
}

static uint32_t prv_apb_mask(uint32_t pclk) {
  return pclk == STM32L5_CLK_PCLK1 ? RCC_CFGR_PPRE1_MASK : RCC_CFGR_PPRE2_MASK;
}

// Turns an oscillator or the PLL on, at bit on of a register, and waits for its ready bit
static int prv_osc_on(const struct pbl_clk_stm32l5 *rcc, uint32_t offset, uint32_t on, uint32_t rdy,
                      uint32_t timeout_us) {
  pbl_modifyl(0U, on, rcc->base + offset);

  return PBL_POLL_BUSY_US((prv_getreg(rcc, offset) & rdy) != 0U, 1U, timeout_us);
}

static int prv_hse_on(const struct pbl_clk_stm32l5 *rcc) {
  return prv_osc_on(rcc, STM32L5_RCC_CR_OFFSET, RCC_CR_HSEON, RCC_CR_HSERDY, HSERDY_TIMEOUT_US);
}

// The LSE is in the backup domain, written with its protection lifted. It stays on, and goes
// to the peripherals and to the MSI besides the RTC.
static int prv_lse_on(const struct pbl_clk_stm32l5 *rcc) {
  int ret;

  pbl_modifyl(0U, PWR_CR1_DBP, rcc->pwr + STM32L5_PWR_CR1_OFFSET);

  ret =
      prv_osc_on(rcc, STM32L5_RCC_BDCR_OFFSET, RCC_BDCR_LSEON, RCC_BDCR_LSERDY, LSERDY_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  return prv_osc_on(rcc, STM32L5_RCC_BDCR_OFFSET, RCC_BDCR_LSESYSEN, RCC_BDCR_LSESYSRDY,
                    OSCRDY_TIMEOUT_US);
}

// The range of the MSI is the one of CR once selected there, the one the reset or Standby left
// in CSR until then
static uint32_t prv_msi_range(const struct pbl_clk_stm32l5 *rcc) {
  uint32_t cr = prv_getreg(rcc, STM32L5_RCC_CR_OFFSET);

  if ((cr & RCC_CR_MSIRGSEL) != 0U) {
    return PBL_FIELD_GET(RCC_CR_MSIRANGE_MASK, cr);
  }

  return PBL_FIELD_GET(RCC_CSR_MSISRANGE_MASK, prv_getreg(rcc, STM32L5_RCC_CSR_OFFSET));
}

// The RTC clock is in the backup domain too
static int prv_rtc_on(const struct pbl_clk_stm32l5 *rcc, bool on) {
  pbl_modifyl(0U, PWR_CR1_DBP, rcc->pwr + STM32L5_PWR_CR1_OFFSET);
  pbl_modifyl(on ? 0U : RCC_BDCR_RTCEN, on ? RCC_BDCR_RTCEN : 0U,
              rcc->base + STM32L5_RCC_BDCR_OFFSET);

  return 0;
}

static bool prv_is_pll(uint32_t id) {
  return id >= STM32L5_CLK_PLL_P && id <= STM32L5_CLK_PLL_R;
}

static bool prv_pll_on(const struct pbl_clk_stm32l5 *rcc) {
  return (prv_getreg(rcc, STM32L5_RCC_CR_OFFSET) & RCC_CR_PLLON) != 0U;
}

static void prv_update_core_clock(const struct pbl_clk_controller *ctrl) {
  uint64_t rate_mhz;

  if (pbl_clk_get_rate(&CLK(ctrl, STM32L5_CLK_HCLK), &rate_mhz) == 0) {
    pbl_cycles_per_sec_set((uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ));
  }
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  const struct gate *gate;

  switch (id) {
    case STM32L5_CLK_MSI:
      return prv_osc_on(rcc, STM32L5_RCC_CR_OFFSET, RCC_CR_MSION, RCC_CR_MSIRDY, OSCRDY_TIMEOUT_US);
    case STM32L5_CLK_HSI16:
      return prv_osc_on(rcc, STM32L5_RCC_CR_OFFSET, RCC_CR_HSION, RCC_CR_HSIRDY, OSCRDY_TIMEOUT_US);
    case STM32L5_CLK_HSE:
      return prv_hse_on(rcc);
    case STM32L5_CLK_HSI48:
      return prv_osc_on(rcc, STM32L5_RCC_CRRCR_OFFSET, RCC_CRRCR_HSI48ON, RCC_CRRCR_HSI48RDY,
                        OSCRDY_TIMEOUT_US);
    case STM32L5_CLK_LSI:
      return prv_osc_on(rcc, STM32L5_RCC_CSR_OFFSET, RCC_CSR_LSION, RCC_CSR_LSIRDY,
                        OSCRDY_TIMEOUT_US);
    case STM32L5_CLK_LSE:
      return prv_lse_on(rcc);
    case STM32L5_CLK_RTC:
      return prv_rtc_on(rcc, true);
    default:
      break;
  }

  gate = prv_gate(id);
  if (gate == nullptr) {
    return 0;
  }

  pbl_modifyl(0U, PBL_BIT(gate->bit), rcc->base + gate->reg);
  // The clock runs two cycles after the write; the read back waits for them
  (void)prv_getreg(rcc, gate->reg);

  return 0;
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  const struct gate *gate;

  switch (id) {
    case STM32L5_CLK_HSI48:
      pbl_modifyl(RCC_CRRCR_HSI48ON, 0U, rcc->base + STM32L5_RCC_CRRCR_OFFSET);
      return 0;
    case STM32L5_CLK_LSI:
      pbl_modifyl(RCC_CSR_LSION, 0U, rcc->base + STM32L5_RCC_CSR_OFFSET);
      return 0;
    case STM32L5_CLK_RTC:
      return prv_rtc_on(rcc, false);
    default:
      break;
  }

  gate = prv_gate(id);
  if (gate != nullptr) {
    pbl_modifyl(PBL_BIT(gate->bit), 0U, rcc->base + gate->reg);
  }

  return 0;
}

// The kernel clock a peripheral selects
static int prv_get_kernel_parent(const struct pbl_clk_controller *ctrl, const struct gate *gate,
                                 struct pbl_clk *parent) {
  uint32_t sel = (pbl_readl(prv_sel_reg(ctrl, gate)) >> gate->sel_shift) & prv_kernel_mask(gate);
  uint32_t id = s_kernel_parents[gate->kernel][sel];

  if (id == NONE) {
    return -ENOTSUP;
  }
  if (id == CLK48) {
    return prv_get_kernel_parent(ctrl, prv_gate(STM32L5_CLK_RNG), parent);
  }

  *parent = CLK(ctrl, id == BUS ? prv_bus(gate) : id);

  return 0;
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);

  switch (id) {
    case STM32L5_CLK_HSE:
      *parent = rcc->hse;
      return 0;
    case STM32L5_CLK_LSE:
      *parent = rcc->lse;
      return 0;
    case STM32L5_CLK_MSI:
      // The LSE trims it in PLL mode
      if ((prv_getreg(rcc, STM32L5_RCC_CR_OFFSET) & RCC_CR_MSIPLLEN) == 0U) {
        return -ENOENT;
      }
      *parent = CLK(ctrl, STM32L5_CLK_LSE);
      return 0;
    case STM32L5_CLK_HSI16:
    case STM32L5_CLK_HSI48:
    case STM32L5_CLK_LSI:
      return -ENOENT;
    case STM32L5_CLK_PLLSRC:
      switch (PBL_FIELD_GET(RCC_PLLCFGR_PLLSRC_MASK, prv_getreg(rcc, STM32L5_RCC_PLLCFGR_OFFSET))) {
        case RCC_PLLCFGR_PLLSRC_MSI:
          *parent = CLK(ctrl, STM32L5_CLK_MSI);
          return 0;
        case RCC_PLLCFGR_PLLSRC_HSI16:
          *parent = CLK(ctrl, STM32L5_CLK_HSI16);
          return 0;
        case RCC_PLLCFGR_PLLSRC_HSE:
          *parent = CLK(ctrl, STM32L5_CLK_HSE);
          return 0;
        default:
          return -ENOENT;
      }
    case STM32L5_CLK_PLL_P:
    case STM32L5_CLK_PLL_Q:
    case STM32L5_CLK_PLL_R:
    case STM32L5_CLK_PLLSAI1_P:
      *parent = CLK(ctrl, STM32L5_CLK_PLLSRC);
      return 0;
    case STM32L5_CLK_SYS:
      switch (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, prv_getreg(rcc, STM32L5_RCC_CFGR_OFFSET))) {
        case RCC_CFGR_SW_MSI:
          *parent = CLK(ctrl, STM32L5_CLK_MSI);
          return 0;
        case RCC_CFGR_SW_HSI16:
          *parent = CLK(ctrl, STM32L5_CLK_HSI16);
          return 0;
        case RCC_CFGR_SW_HSE:
          *parent = CLK(ctrl, STM32L5_CLK_HSE);
          return 0;
        default:
          *parent = CLK(ctrl, STM32L5_CLK_PLL_R);
          return 0;
      }
    case STM32L5_CLK_HCLK:
      *parent = CLK(ctrl, STM32L5_CLK_SYS);
      return 0;
    case STM32L5_CLK_PCLK1:
    case STM32L5_CLK_PCLK2:
      *parent = CLK(ctrl, STM32L5_CLK_HCLK);
      return 0;
    case STM32L5_CLK_RTC:
      switch (PBL_FIELD_GET(RCC_BDCR_RTCSEL_MASK, prv_getreg(rcc, STM32L5_RCC_BDCR_OFFSET))) {
        case RCC_BDCR_RTCSEL_LSE:
          *parent = CLK(ctrl, STM32L5_CLK_LSE);
          return 0;
        case RCC_BDCR_RTCSEL_LSI:
          *parent = CLK(ctrl, STM32L5_CLK_LSI);
          return 0;
        case RCC_BDCR_RTCSEL_HSE:
          *parent = CLK(ctrl, STM32L5_CLK_HSE);
          return 0;
        default:
          return -ENOENT;
      }
    default: {
      const struct gate *gate = prv_gate(id);

      if (gate == nullptr) {
        return -EINVAL;
      }
      if (gate->kernel != KERNEL_NONE) {
        return prv_get_kernel_parent(ctrl, gate, parent);
      }
      *parent = CLK(ctrl, prv_bus(gate));
      return 0;
    }
  }
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  uint32_t cfgr = prv_getreg(rcc, STM32L5_RCC_CFGR_OFFSET);

  switch (id) {
    case STM32L5_CLK_MSI: {
      uint32_t range = prv_msi_range(rcc);

      if (range >= PBL_ARRAY_SIZE(s_msi_hz)) {
        return -ENOTSUP;
      }
      // Nominal: trimmed by the LSE, a range runs at the multiple of it nearest to this rate
      *rate_mhz = (uint64_t)s_msi_hz[range] * PBL_MILLIHZ_PER_HZ;
      return 0;
    }
    case STM32L5_CLK_HSI16:
      *rate_mhz = STM32L5_HSI16_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case STM32L5_CLK_HSI48:
      *rate_mhz = STM32L5_HSI48_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case STM32L5_CLK_LSI:
      *rate_mhz = STM32L5_LSI_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case STM32L5_CLK_PLL_P:
    case STM32L5_CLK_PLL_Q:
    case STM32L5_CLK_PLL_R: {
      uint32_t pllcfgr = prv_getreg(rcc, STM32L5_RCC_PLLCFGR_OFFSET);
      uint32_t div;

      if (!prv_pll_on(rcc)) {
        *rate_mhz = 0U;
        return 0;
      }

      if (id == STM32L5_CLK_PLL_P) {
        div = PBL_FIELD_GET(RCC_PLLCFGR_PLLPDIV_MASK, pllcfgr);
        if (div == 0U) {
          div = (pllcfgr & RCC_PLLCFGR_PLLP) != 0U ? 17U : 7U;
        }
      } else {
        div = 2U * (PBL_FIELD_GET(
                        id == STM32L5_CLK_PLL_Q ? RCC_PLLCFGR_PLLQ_MASK : RCC_PLLCFGR_PLLR_MASK,
                        pllcfgr) +
                    1U);
      }

      *rate_mhz = parent_mhz / (PBL_FIELD_GET(RCC_PLLCFGR_PLLM_MASK, pllcfgr) + 1U) *
                  PBL_FIELD_GET(RCC_PLLCFGR_PLLN_MASK, pllcfgr) / div;
      return 0;
    }
    case STM32L5_CLK_PLLSAI1_P: {
      uint32_t cfg = prv_getreg(rcc, STM32L5_RCC_PLLSAI1CFGR_OFFSET);
      uint32_t div = PBL_FIELD_GET(RCC_PLLCFGR_PLLPDIV_MASK, cfg);

      if ((prv_getreg(rcc, STM32L5_RCC_CR_OFFSET) & RCC_CR_PLLSAI1ON) == 0U) {
        *rate_mhz = 0U;
        return 0;
      }
      if (div == 0U) {
        div = (cfg & RCC_PLLCFGR_PLLP) != 0U ? 17U : 7U;
      }

      *rate_mhz = parent_mhz / (PBL_FIELD_GET(RCC_PLLCFGR_PLLM_MASK, cfg) + 1U) *
                  PBL_FIELD_GET(RCC_PLLCFGR_PLLN_MASK, cfg) / div;
      return 0;
    }
    case STM32L5_CLK_HCLK:
      *rate_mhz = parent_mhz / prv_ahb_div(PBL_FIELD_GET(RCC_CFGR_HPRE_MASK, cfgr));
      return 0;
    case STM32L5_CLK_PCLK1:
    case STM32L5_CLK_PCLK2:
      *rate_mhz = parent_mhz / prv_apb_div(PBL_FIELD_GET(prv_apb_mask(id), cfgr));
      return 0;
    case STM32L5_CLK_RTC:
      *rate_mhz = PBL_FIELD_GET(RCC_BDCR_RTCSEL_MASK, prv_getreg(rcc, STM32L5_RCC_BDCR_OFFSET)) ==
                          RCC_BDCR_RTCSEL_HSE
                      ? parent_mhz / RTC_HSE_DIV
                      : parent_mhz;
      return 0;
    default: {
      const struct gate *gate = prv_gate(id);

      *rate_mhz = parent_mhz;
      if (gate != nullptr && gate->timer != 0U &&
          prv_apb_div(PBL_FIELD_GET(prv_apb_mask(prv_bus(gate)), cfgr)) > 1U) {
        *rate_mhz *= 2U;
      }
      return 0;
    }
  }
}

static int prv_set_pllsrc(const struct pbl_clk_controller *ctrl, const struct pbl_clk *parent) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  uint32_t sel;
  int ret;

  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  switch (parent->id) {
    case STM32L5_CLK_MSI:
      sel = RCC_PLLCFGR_PLLSRC_MSI;
      break;
    case STM32L5_CLK_HSI16:
      sel = RCC_PLLCFGR_PLLSRC_HSI16;
      break;
    case STM32L5_CLK_HSE:
      sel = RCC_PLLCFGR_PLLSRC_HSE;
      break;
    default:
      return -EINVAL;
  }

  // It changes only while the PLL is off
  if (prv_pll_on(rcc)) {
    return PBL_FIELD_GET(RCC_PLLCFGR_PLLSRC_MASK, prv_getreg(rcc, STM32L5_RCC_PLLCFGR_OFFSET)) ==
                   sel
               ? 0
               : -EBUSY;
  }

  ret = prv_enable(ctrl, parent->id);
  if (ret != 0) {
    return ret;
  }

  prv_modify(rcc, STM32L5_RCC_PLLCFGR_OFFSET, RCC_PLLCFGR_PLLSRC_MASK, sel);

  return 0;
}

// Switches the system clock. HCLK going above 80 MHz from below gets there halved first, for at
// least 1 us.
static int prv_set_sys_parent(const struct pbl_clk_controller *ctrl, const struct pbl_clk *parent) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  uint32_t hpre = PBL_FIELD_GET(RCC_CFGR_HPRE_MASK, prv_getreg(rcc, STM32L5_RCC_CFGR_OFFSET));
  uint32_t hdiv = prv_ahb_div(hpre);
  uint64_t old_mhz;
  uint64_t rate_mhz;
  bool step;
  uint32_t sw;
  int ret;

  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  switch (parent->id) {
    case STM32L5_CLK_MSI:
      sw = RCC_CFGR_SW_MSI;
      break;
    case STM32L5_CLK_HSI16:
      sw = RCC_CFGR_SW_HSI16;
      break;
    case STM32L5_CLK_HSE:
      sw = RCC_CFGR_SW_HSE;
      break;
    case STM32L5_CLK_PLL_R:
      sw = RCC_CFGR_SW_PLL;
      // Assigned parents come before assigned rates: the rate of PLL R starts it, then switches
      if ((prv_getreg(rcc, STM32L5_RCC_CR_OFFSET) & RCC_CR_PLLRDY) == 0U) {
        s_sys_on_pll = true;
        return 0;
      }
      break;
    default:
      return -EINVAL;
  }

  ret = prv_enable(ctrl, parent->id);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(parent, &rate_mhz);
  if (ret != 0) {
    return ret;
  }
  if (rate_mhz > SYS_MAX_MHZ) {
    return -EINVAL;
  }
  ret = pbl_clk_get_rate(&CLK(ctrl, STM32L5_CLK_SYS), &old_mhz);
  if (ret != 0) {
    return ret;
  }

  step = (old_mhz / hdiv > HCLK_STEP_MHZ) != (rate_mhz / hdiv > HCLK_STEP_MHZ);
  if (step) {
    prv_modify(rcc, STM32L5_RCC_CFGR_OFFSET, RCC_CFGR_HPRE_MASK, (uint32_t)prv_ahb_pre(hdiv * 2U));
  }

  prv_modify(rcc, STM32L5_RCC_CFGR_OFFSET, RCC_CFGR_SW_MASK, sw);
  while (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, prv_getreg(rcc, STM32L5_RCC_CFGR_OFFSET)) != sw) {
  }
  prv_update_core_clock(ctrl);

  if (step) {
    pbl_busy_wait_us(1U);
    prv_modify(rcc, STM32L5_RCC_CFGR_OFFSET, RCC_CFGR_HPRE_MASK, hpre);
    prv_update_core_clock(ctrl);
  }

  return 0;
}

// The selection only changes after a reset of the backup domain, which would stop the LSE and
// lose the time: it is set once, from the first boot
static int prv_set_rtc_parent(const struct pbl_clk_controller *ctrl, const struct pbl_clk *parent) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  uint32_t cur = PBL_FIELD_GET(RCC_BDCR_RTCSEL_MASK, prv_getreg(rcc, STM32L5_RCC_BDCR_OFFSET));
  uint32_t sel;

  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  switch (parent->id) {
    case STM32L5_CLK_LSE:
      sel = RCC_BDCR_RTCSEL_LSE;
      break;
    case STM32L5_CLK_LSI:
      sel = RCC_BDCR_RTCSEL_LSI;
      break;
    case STM32L5_CLK_HSE:
      sel = RCC_BDCR_RTCSEL_HSE;
      break;
    default:
      return -EINVAL;
  }

  if (cur == sel) {
    return 0;
  }

  if (cur != RCC_BDCR_RTCSEL_NONE) {
    return -EBUSY;
  }

  pbl_modifyl(0U, PWR_CR1_DBP, rcc->pwr + STM32L5_PWR_CR1_OFFSET);
  prv_modify(rcc, STM32L5_RCC_BDCR_OFFSET, RCC_BDCR_RTCSEL_MASK, sel);

  return 0;
}

// The MSI takes the LSE as its parent to be trimmed by it, in PLL mode, which only a reset or
// the LSE stopping leaves
static int prv_set_msi_parent(const struct pbl_clk_controller *ctrl, const struct pbl_clk *parent) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  int ret;

  if (parent->ctrl != ctrl || parent->id != STM32L5_CLK_LSE) {
    return -EINVAL;
  }

  ret = prv_lse_on(rcc);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(0U, RCC_CR_MSIPLLEN, rcc->base + STM32L5_RCC_CR_OFFSET);

  return 0;
}

// Selects the range of a rate of the MSI, which the PLL must not be running on. The range only
// changes while the MSI is off, or on and ready.
static int prv_msi_set_rate(const struct pbl_clk_controller *ctrl, uint64_t rate_mhz) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  uint32_t cr = prv_getreg(rcc, STM32L5_RCC_CR_OFFSET);

  if (rate_mhz > SYS_MAX_MHZ) {
    return -EINVAL;
  }

  for (uint32_t range = 0U; range < PBL_ARRAY_SIZE(s_msi_hz); range++) {
    if ((uint64_t)s_msi_hz[range] * PBL_MILLIHZ_PER_HZ != rate_mhz) {
      continue;
    }

    if (range == prv_msi_range(rcc)) {
      return 0;
    }
    if (prv_pll_on(rcc) &&
        PBL_FIELD_GET(RCC_PLLCFGR_PLLSRC_MASK, prv_getreg(rcc, STM32L5_RCC_PLLCFGR_OFFSET)) ==
            RCC_PLLCFGR_PLLSRC_MSI) {
      return -EBUSY;
    }
    if ((cr & RCC_CR_MSION) != 0U) {
      int ret = PBL_POLL_BUSY_US((prv_getreg(rcc, STM32L5_RCC_CR_OFFSET) & RCC_CR_MSIRDY) != 0U, 1U,
                                 OSCRDY_TIMEOUT_US);

      if (ret != 0) {
        return ret;
      }
    }

    pbl_modifyl(RCC_CR_MSIRANGE_MASK, PBL_FIELD_PREP(RCC_CR_MSIRANGE_MASK, range) | RCC_CR_MSIRGSEL,
                rcc->base + STM32L5_RCC_CR_OFFSET);
    prv_update_core_clock(ctrl);

    return 0;
  }

  return -EINVAL;
}

static int prv_set_kernel_parent(const struct pbl_clk_controller *ctrl, const struct gate *gate,
                                 const struct pbl_clk *parent) {
  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  const uint32_t mask = prv_kernel_mask(gate);

  for (uint32_t sel = 0U; sel <= mask; sel++) {
    uint32_t id = s_kernel_parents[gate->kernel][sel];

    if ((id == CLK48 && prv_set_kernel_parent(ctrl, prv_gate(STM32L5_CLK_RNG), parent) == 0) ||
        (id != NONE && id != CLK48 && (id == BUS ? prv_bus(gate) : id) == parent->id)) {
      pbl_modifyl(mask << gate->sel_shift, sel << gate->sel_shift, prv_sel_reg(ctrl, gate));
      return 0;
    }
  }

  return -EINVAL;
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  switch (id) {
    case STM32L5_CLK_MSI:
      return prv_set_msi_parent(ctrl, parent);
    case STM32L5_CLK_PLLSRC:
      return prv_set_pllsrc(ctrl, parent);
    case STM32L5_CLK_SYS:
      return prv_set_sys_parent(ctrl, parent);
    case STM32L5_CLK_RTC:
      return prv_set_rtc_parent(ctrl, parent);
    default: {
      const struct gate *gate = prv_gate(id);

      if (gate == nullptr || gate->kernel == KERNEL_NONE) {
        return -EINVAL;
      }
      return prv_set_kernel_parent(ctrl, gate, parent);
    }
  }
}

// The divider of an output: P divides by 2 to 31, Q and R by 2, 4, 6 or 8
static bool prv_pll_div_ok(uint32_t id, uint32_t div) {
  if (id == STM32L5_CLK_PLL_P) {
    return div >= PLL_DIVP_MIN && div <= PLL_DIVP_MAX;
  }

  return div >= 2U && div <= PLL_DIVQR_MAX && div % 2U == 0U;
}

// Configures the PLL for one of its outputs, with the reference within limits and the other
// outputs at the same rate, or as close below it as their dividers allow, then starts it. The
// PLL must not run the system clock.
static int prv_pll_set_rate(const struct pbl_clk_stm32l5 *rcc, uint32_t id, uint64_t rate_mhz,
                            uint64_t src_mhz) {
  uint32_t rate_hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
  uint32_t src_hz = (uint32_t)(src_mhz / PBL_MILLIHZ_PER_HZ);

  if (rate_hz == 0U || rate_hz > PLL_VCO_MAX_HZ || src_hz == 0U ||
      (uint64_t)rate_hz * PBL_MILLIHZ_PER_HZ != rate_mhz) {
    return -EINVAL;
  }

  if (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, prv_getreg(rcc, STM32L5_RCC_CFGR_OFFSET)) ==
      RCC_CFGR_SW_PLL) {
    return -EBUSY;
  }

  for (uint32_t div = 2U; div <= PLL_DIVP_MAX && rate_hz <= PLL_VCO_MAX_HZ / div; div++) {
    uint32_t vco_hz = rate_hz * div;
    uint32_t qr = PBL_MIN(div + div % 2U, PLL_DIVQR_MAX);

    if (!prv_pll_div_ok(id, div) || vco_hz < PLL_VCO_MIN_HZ) {
      continue;
    }

    for (uint32_t m = 1U; m <= PLL_DIVM_MAX; m++) {
      uint32_t ref_hz = src_hz / m;
      uint32_t n;

      if (src_hz % m != 0U || ref_hz < PLL_REF_MIN_HZ || ref_hz > PLL_REF_MAX_HZ ||
          vco_hz % ref_hz != 0U) {
        continue;
      }
      n = vco_hz / ref_hz;
      if (n < PLL_DIVN_MIN || n > PLL_DIVN_MAX) {
        continue;
      }

      pbl_modifyl(RCC_CR_PLLON, 0U, rcc->base + STM32L5_RCC_CR_OFFSET);
      while ((prv_getreg(rcc, STM32L5_RCC_CR_OFFSET) & RCC_CR_PLLRDY) != 0U) {
      }

      pbl_modifyl(RCC_PLLCFGR_PLLM_MASK | RCC_PLLCFGR_PLLN_MASK | RCC_PLLCFGR_PLLPEN |
                      RCC_PLLCFGR_PLLQEN | RCC_PLLCFGR_PLLQ_MASK | RCC_PLLCFGR_PLLREN |
                      RCC_PLLCFGR_PLLR_MASK | RCC_PLLCFGR_PLLPDIV_MASK,
                  PBL_FIELD_PREP(RCC_PLLCFGR_PLLM_MASK, m - 1U) |
                      PBL_FIELD_PREP(RCC_PLLCFGR_PLLN_MASK, n) | RCC_PLLCFGR_PLLPEN |
                      RCC_PLLCFGR_PLLQEN | PBL_FIELD_PREP(RCC_PLLCFGR_PLLQ_MASK, qr / 2U - 1U) |
                      RCC_PLLCFGR_PLLREN | PBL_FIELD_PREP(RCC_PLLCFGR_PLLR_MASK, qr / 2U - 1U) |
                      PBL_FIELD_PREP(RCC_PLLCFGR_PLLPDIV_MASK, div),
                  rcc->base + STM32L5_RCC_PLLCFGR_OFFSET);

      return prv_osc_on(rcc, STM32L5_RCC_CR_OFFSET, RCC_CR_PLLON, RCC_CR_PLLRDY, PLLRDY_TIMEOUT_US);
    }
  }

  return -EINVAL;
}

static void prv_write_pllsai1(const struct pbl_clk_stm32l5 *rcc, uint32_t m, uint32_t n,
                              uint32_t p) {
  const uint32_t src =
      PBL_FIELD_GET(RCC_PLLCFGR_PLLSRC_MASK, prv_getreg(rcc, STM32L5_RCC_PLLCFGR_OFFSET));

  pbl_writel(PBL_FIELD_PREP(RCC_PLLCFGR_PLLSRC_MASK, src) |
                 PBL_FIELD_PREP(RCC_PLLCFGR_PLLM_MASK, m - 1U) |
                 PBL_FIELD_PREP(RCC_PLLCFGR_PLLN_MASK, n) | RCC_PLLCFGR_PLLPEN |
                 PBL_FIELD_PREP(RCC_PLLCFGR_PLLPDIV_MASK, p),
             rcc->base + STM32L5_RCC_PLLSAI1CFGR_OFFSET);
}

// Configures PLLSAI1 for the rate of its P output nearest to the one asked, from the source of the
// main PLL, as audio rates need, then starts it
static int prv_pllsai1_set_rate(const struct pbl_clk_stm32l5 *rcc, uint64_t rate_mhz,
                                uint64_t src_mhz) {
  uint64_t best_err = UINT64_MAX;
  uint32_t best_m = 0U, best_n = 0U, best_p = 0U;

  if (rate_mhz == 0U || src_mhz == 0U) {
    return -EINVAL;
  }

  for (uint32_t m = 1U; m <= PLL_DIVM_MAX; m++) {
    uint64_t ref_mhz = src_mhz / m;

    if (ref_mhz < (uint64_t)PLL_REF_MIN_HZ * PBL_MILLIHZ_PER_HZ ||
        ref_mhz > (uint64_t)PLL_REF_MAX_HZ * PBL_MILLIHZ_PER_HZ) {
      continue;
    }
    for (uint32_t n = PLL_DIVN_MIN; n <= PLL_DIVN_MAX; n++) {
      uint64_t vco_mhz = ref_mhz * n;

      if (vco_mhz < (uint64_t)PLL_VCO_MIN_HZ * PBL_MILLIHZ_PER_HZ ||
          vco_mhz > (uint64_t)PLL_VCO_MAX_HZ * PBL_MILLIHZ_PER_HZ) {
        continue;
      }
      for (uint32_t p = PLL_DIVP_MIN; p <= PLL_DIVP_MAX; p++) {
        uint64_t out_mhz = vco_mhz / p;
        uint64_t err = out_mhz > rate_mhz ? out_mhz - rate_mhz : rate_mhz - out_mhz;

        if (err < best_err) {
          best_err = err;
          best_m = m;
          best_n = n;
          best_p = p;
        }
      }
    }
  }

  if (best_p == 0U) {
    return -EINVAL;
  }

  pbl_modifyl(RCC_CR_PLLSAI1ON, 0U, rcc->base + STM32L5_RCC_CR_OFFSET);
  while ((prv_getreg(rcc, STM32L5_RCC_CR_OFFSET) & RCC_CR_PLLSAI1RDY) != 0U) {
  }

  prv_write_pllsai1(rcc, best_m, best_n, best_p);

  return prv_osc_on(rcc, STM32L5_RCC_CR_OFFSET, RCC_CR_PLLSAI1ON, RCC_CR_PLLSAI1RDY,
                    PLLRDY_TIMEOUT_US);
}

static int prv_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                        uint64_t parent_mhz) {
  const struct pbl_clk_stm32l5 *rcc = prv_rcc(ctrl);
  uint32_t div;
  int pre;

  if (prv_is_pll(id)) {
    int ret = prv_pll_set_rate(rcc, id, rate_mhz, parent_mhz);

    if (ret == 0 && id == STM32L5_CLK_PLL_R && s_sys_on_pll) {
      s_sys_on_pll = false;
      ret = prv_set_sys_parent(ctrl, &CLK(ctrl, STM32L5_CLK_PLL_R));
    }
    return ret;
  }

  if (id == STM32L5_CLK_MSI) {
    return prv_msi_set_rate(ctrl, rate_mhz);
  }

  if (id == STM32L5_CLK_PLLSAI1_P) {
    return prv_pllsai1_set_rate(rcc, rate_mhz, parent_mhz);
  }

  if (rate_mhz == 0U || rate_mhz > SYS_MAX_MHZ || parent_mhz % rate_mhz != 0U) {
    return -EINVAL;
  }
  div = (uint32_t)(parent_mhz / rate_mhz);

  switch (id) {
    case STM32L5_CLK_HCLK:
      pre = prv_ahb_pre(div);
      if (pre < 0) {
        return -EINVAL;
      }
      prv_modify(rcc, STM32L5_RCC_CFGR_OFFSET, RCC_CFGR_HPRE_MASK, (uint32_t)pre);
      prv_update_core_clock(ctrl);
      return 0;
    case STM32L5_CLK_PCLK1:
    case STM32L5_CLK_PCLK2:
      pre = prv_apb_pre(div);
      if (pre < 0) {
        return -EINVAL;
      }
      prv_modify(rcc, STM32L5_RCC_CFGR_OFFSET, prv_apb_mask(id), (uint32_t)pre);
      return 0;
    default:
      return -EINVAL;
  }
}

const struct pbl_clk_controller_ops pbl_clk_stm32l5_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
  .set_rate = prv_set_rate,
};

// Any rate runs in range 0, which the reset leaves in range 2
int pbl_clk_stm32l5_init(const struct pbl_device *dev) {
  const struct pbl_clk_stm32l5 *rcc = PBL_CONTAINER_OF(dev, const struct pbl_clk_stm32l5, ctrl.dev);
  int ret;

  ret = pbl_clk_enable(&CLK(&rcc->ctrl, STM32L5_CLK_PWR));
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(PWR_CR1_VOS_MASK, PBL_FIELD_PREP(PWR_CR1_VOS_MASK, PWR_CR1_VOS_RANGE0),
              rcc->pwr + STM32L5_PWR_CR1_OFFSET);
  ret = PBL_POLL_BUSY_US((pbl_readl(rcc->pwr + STM32L5_PWR_SR2_OFFSET) & PWR_SR2_VOSF) == 0U, 1U,
                         VOSRDY_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  return pbl_clk_assign(rcc->assigned);
}

#include PBL_DT_INSTANCES(st_stm32l5_rcc_clk)
