/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/stm32f4.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <dt-bindings/clock/stm32fx-clock.h>
#include <hardware/stm32f4_pwr.h>
#include <hardware/stm32f4_rcc.h>

// Oscillators
#define ID_HSI STM32F4_CLK_ID(1, CLK_HSI)
#define ID_LSE STM32F4_CLK_ID(1, CLK_LSE)
// RTC kernel clock
#define ID_RTC STM32F4_CLK_ID(1, CLK_RTC)
// Bus clocks
#define ID_SYSCLK STM32F4_CLK_ID(1, CLK_SYSCLK)
#define ID_HCLK   STM32F4_CLK_ID(1, CLK_HCLK)
#define ID_PCLK1  STM32F4_CLK_ID(1, CLK_PCLK1)
#define ID_PCLK2  STM32F4_CLK_ID(1, CLK_PCLK2)
// Timer kernel clocks
#define ID_TIMCLK1 STM32F4_CLK_ID(1, CLK_TIMCLK1)
#define ID_TIMCLK2 STM32F4_CLK_ID(1, CLK_TIMCLK2)
// Main PLL
#define ID_VCO_IN STM32F4_CLK_ID(1, CLK_VCO_IN)
#define ID_VCO    STM32F4_CLK_ID(1, CLK_VCO)
#define ID_PLL_P  STM32F4_CLK_ID(1, CLK_PLL_P)
#define ID_PLL_Q  STM32F4_CLK_ID(1, CLK_PLL_Q)
// I2S PLL, on the input of the main PLL
#define ID_VCO_I2S STM32F4_CLK_ID(1, PLL_VCO_I2S)
#define ID_I2S     STM32F4_CLK_ID(1, CLK_I2S)
// Clock output 1
#define ID_MCO1 STM32F4_CLK_ID(1, CLK_MCO1)
static_assert(STM32F4_CLK_ID(1, CLK_MCO1 + 1) == PBL_CLK_STM32F4_NUM_CLKS);

// The LSE is a 32.768 kHz crystal or clock
#define LSE_HZ 32768U

#define LSERDY_TIMEOUT_US 2000000U
#define PLLRDY_TIMEOUT_US 10000U
#define SWS_TIMEOUT_US    1000U

// 32 gates per bus: AHB1, AHB2, AHB3, APB1, APB2
#define GATE_BUS(id) ((id) >> 5)
#define BUS_APB1     3U
#define BUS_APB2     4U

#define APB1_TIMERS 0x000001ffU
#define APB2_TIMERS 0x00070003U

#define MHZ(n) ((uint64_t)(n) * 1000000ULL * PBL_MILLIHZ_PER_HZ)

// Maximums without over-drive
#define SYSCLK_MAX_MHZ MHZ(168)
#define PCLK1_MAX_MHZ  MHZ(42)
#define PCLK2_MAX_MHZ  MHZ(84)

// PLL input, VCO and divider ranges
#define VCO_IN_MIN_MHZ MHZ(1)
#define VCO_IN_MAX_MHZ MHZ(2)
#define VCO_MIN_MHZ    MHZ(100)
#define VCO_MAX_MHZ    MHZ(432)
#define PLLM_MIN       2U
#define PLLM_MAX       63U
#define PLLN_MIN       50U
#define PLLN_MAX       432U
#define PLLQ_MIN       2U
#define PLLQ_MAX       15U
#define PLLI2SR_MIN    2U
#define PLLI2SR_MAX    7U

// Fields of the PLL registers, the other bits written 0
#define PLLCFGR_FIELDS                                                     \
  (RCC_PLLCFGR_PLLM_MASK | RCC_PLLCFGR_PLLN_MASK | RCC_PLLCFGR_PLLP_MASK | \
   RCC_PLLCFGR_PLLSRC_HSE | RCC_PLLCFGR_PLLQ_MASK)
#define PLLI2SCFGR_FIELDS (RCC_PLLI2SCFGR_N_MASK | RCC_PLLI2SCFGR_R_MASK)

// The system clock goes to PLL P once the PLL starts
static bool s_sys_on_pll;

static const struct pbl_clk_stm32f4 *prv_rcc(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_stm32f4, ctrl);
}

static inline uint32_t prv_getreg(const struct pbl_clk_stm32f4 *rcc, uint32_t offset) {
  return pbl_readl(rcc->base + offset);
}

static inline void prv_modify(const struct pbl_clk_stm32f4 *rcc, uint32_t offset, uint32_t mask,
                              uint32_t value) {
  pbl_modifyl(mask, PBL_FIELD_PREP(mask, value), rcc->base + offset);
}

// The backup domain, where the LSE and the RTC clock are, takes writes with its protection lifted,
// which stays so
static void prv_backup_unlock(const struct pbl_clk_stm32f4 *rcc) {
  pbl_modifyl(0U, PWR_CR_DBP, rcc->pwr + STM32F4_PWR_CR_OFFSET);
}

// It stays on, and keeps running across resets
static int prv_lse_on(const struct pbl_clk_stm32f4 *rcc) {
  if ((prv_getreg(rcc, STM32F4_RCC_BDCR_OFFSET) & RCC_BDCR_LSERDY) != 0U) {
    return 0;
  }

  prv_backup_unlock(rcc);
  if (rcc->lse_bypass) {
    pbl_modifyl(0U, RCC_BDCR_LSEBYP, rcc->base + STM32F4_RCC_BDCR_OFFSET);
  }
  pbl_modifyl(0U, RCC_BDCR_LSEON, rcc->base + STM32F4_RCC_BDCR_OFFSET);

  return PBL_POLL_BUSY_US((prv_getreg(rcc, STM32F4_RCC_BDCR_OFFSET) & RCC_BDCR_LSERDY) != 0U, 100U,
                          LSERDY_TIMEOUT_US);
}

// Runs only while its output is enabled
static int prv_plli2s_on(const struct pbl_clk_stm32f4 *rcc, bool on) {
  if (!on) {
    pbl_modifyl(RCC_CR_PLLI2SON, 0U, rcc->base + STM32F4_RCC_CR_OFFSET);
    return 0;
  }

  pbl_modifyl(0U, RCC_CR_PLLI2SON, rcc->base + STM32F4_RCC_CR_OFFSET);

  return PBL_POLL_BUSY_US((prv_getreg(rcc, STM32F4_RCC_CR_OFFSET) & RCC_CR_PLLI2SRDY) != 0U, 1U,
                          PLLRDY_TIMEOUT_US);
}

static int prv_rtc_on(const struct pbl_clk_stm32f4 *rcc, bool on) {
  prv_backup_unlock(rcc);
  pbl_modifyl(on ? 0U : RCC_BDCR_RTCEN, on ? RCC_BDCR_RTCEN : 0U,
              rcc->base + STM32F4_RCC_BDCR_OFFSET);

  return 0;
}

// Always running; the clock output reaches its pin once its consumer selects it, and the I2S
// PLL runs with its output
static bool prv_is_bus_clk(uint32_t id) {
  return id == ID_HSI || id == ID_SYSCLK || id == ID_HCLK || id == ID_PCLK1 || id == ID_PCLK2 ||
         id == ID_TIMCLK1 || id == ID_TIMCLK2 || (id >= ID_VCO_IN && id <= ID_PLL_Q) ||
         id == ID_MCO1 || id == ID_VCO_I2S;
}

static uintptr_t prv_enr(const struct pbl_clk_stm32f4 *rcc, uint32_t id) {
  uint32_t bus = GATE_BUS(id);

  // APB1ENR follows a reserved word
  return rcc->base + STM32F4_RCC_ENR_OFFSET(bus >= BUS_APB1 ? bus + 1U : bus);
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  uintptr_t enr;

  if (id == ID_LSE) {
    return prv_lse_on(rcc);
  }
  if (id == ID_RTC) {
    return prv_rtc_on(rcc, true);
  }
  if (id == ID_I2S) {
    return prv_plli2s_on(rcc, true);
  }
  if (id >= STM32F4_CLK_NUM_GATES) {
    return prv_is_bus_clk(id) ? 0 : -ENOTSUP;
  }

  enr = prv_enr(rcc, id);
  pbl_writel(pbl_readl(enr) | PBL_BIT(id & 31U), enr);
  // Delay before access
  (void)pbl_readl(enr);

  return 0;
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  uintptr_t enr;

  if (id == ID_LSE) {
    return 0;
  }
  if (id == ID_RTC) {
    return prv_rtc_on(rcc, false);
  }
  if (id == ID_I2S) {
    return prv_plli2s_on(rcc, false);
  }
  if (id >= STM32F4_CLK_NUM_GATES) {
    return prv_is_bus_clk(id) ? 0 : -ENOTSUP;
  }

  enr = prv_enr(rcc, id);
  pbl_writel(pbl_readl(enr) & ~PBL_BIT(id & 31U), enr);

  return 0;
}

static uint32_t prv_ahb_div(uint32_t cfgr) {
  uint32_t hpre = PBL_FIELD_GET(RCC_CFGR_HPRE_MASK, cfgr);

  if (hpre < 8U) {
    return 1U;
  }
  // 2 to 16, then 64 to 512
  return 1U << (hpre - 7U + (hpre >= 12U ? 1U : 0U));
}

static uint32_t prv_apb_div(uint32_t ppre) {
  return ppre < 4U ? 1U : 1U << (ppre - 3U);
}

// 1, then 2 to 5
static uint32_t prv_mco_div(uint32_t mcopre) {
  return mcopre < 4U ? 1U : mcopre - 2U;
}

// The HPRE field of a division, or -EINVAL
static int prv_ahb_pre(uint32_t div) {
  if (div == 1U) {
    return 0;
  }
  for (uint32_t hpre = 8U; hpre <= 15U; hpre++) {
    if (prv_ahb_div(PBL_FIELD_PREP(RCC_CFGR_HPRE_MASK, hpre)) == div) {
      return (int)hpre;
    }
  }

  return -EINVAL;
}

// The PPRE field of a division, or -EINVAL
static int prv_apb_pre(uint32_t div) {
  if (div == 1U) {
    return 0;
  }
  for (uint32_t ppre = 4U; ppre <= 7U; ppre++) {
    if (prv_apb_div(ppre) == div) {
      return (int)ppre;
    }
  }

  return -EINVAL;
}

// Timer clock as a multiple of PCLK
static uint32_t prv_tim_mul(uint32_t ppre, uint32_t dckcfgr) {
  uint32_t div = prv_apb_div(ppre);

  if ((dckcfgr & RCC_DCKCFGR_TIMPRE) != 0U) {
    return div <= 4U ? div : 4U;
  }

  return div == 1U ? 1U : 2U;
}

// PLL register field, written while its PLLs are off
static int prv_pll_field(const struct pbl_clk_stm32f4 *rcc, uint32_t offset, uint32_t fields,
                         uint32_t on, uint32_t mask, uint32_t value) {
  uint32_t cur = prv_getreg(rcc, offset);

  if ((prv_getreg(rcc, STM32F4_RCC_CR_OFFSET) & on) != 0U) {
    return PBL_FIELD_GET(mask, cur) == value ? 0 : -EBUSY;
  }

  pbl_writel((cur & fields & ~mask) | PBL_FIELD_PREP(mask, value), rcc->base + offset);

  return 0;
}

static void prv_update_core_clock(const struct pbl_clk_controller *ctrl) {
  uint64_t rate_mhz;

  if (pbl_clk_get_rate(&(struct pbl_clk)PBL_CLK(ctrl, ID_HCLK), &rate_mhz) == 0) {
    pbl_cycles_per_sec_set((uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ));
  }
}

// Divides the APB clocks down to their maximums at a system clock rate
static void prv_limit_apb(const struct pbl_clk_stm32f4 *rcc, uint64_t sys_mhz) {
  uint32_t cfgr = prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET);
  uint64_t hclk_mhz = sys_mhz / prv_ahb_div(cfgr);
  uint32_t div1 = prv_apb_div(PBL_FIELD_GET(RCC_CFGR_PPRE1_MASK, cfgr));
  uint32_t div2 = prv_apb_div(PBL_FIELD_GET(RCC_CFGR_PPRE2_MASK, cfgr));

  while (hclk_mhz > PCLK1_MAX_MHZ * div1 && div1 < 16U) {
    div1 *= 2U;
  }
  while (hclk_mhz > PCLK2_MAX_MHZ * div2 && div2 < 16U) {
    div2 *= 2U;
  }

  prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, RCC_CFGR_PPRE1_MASK, (uint32_t)prv_apb_pre(div1));
  prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, RCC_CFGR_PPRE2_MASK, (uint32_t)prv_apb_pre(div2));
}

static int prv_set_sys_parent(const struct pbl_clk_controller *ctrl, uint32_t parent_id) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  uint64_t rate_mhz;
  uint32_t sw;
  int ret;

  switch (parent_id) {
    case ID_HSI:
      sw = RCC_CFGR_SWS_HSI;
      break;
    case ID_PLL_P:
      sw = RCC_CFGR_SWS_PLL;
      // Switched once PLL P's rate starts the PLL
      if ((prv_getreg(rcc, STM32F4_RCC_CR_OFFSET) & RCC_CR_PLLRDY) == 0U) {
        s_sys_on_pll = true;
        return 0;
      }
      break;
    default:
      return -EINVAL;
  }

  ret = pbl_clk_get_rate(&(struct pbl_clk)PBL_CLK(ctrl, parent_id), &rate_mhz);
  if (ret != 0) {
    return ret;
  }
  if (rate_mhz == 0U || rate_mhz > SYSCLK_MAX_MHZ) {
    return -EINVAL;
  }

  // The early init set the wait states of the fastest system clock
  prv_limit_apb(rcc, rate_mhz);

  prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, RCC_CFGR_SW_MASK, sw);
  ret = PBL_POLL_BUSY_US(
      PBL_FIELD_GET(RCC_CFGR_SWS_MASK, prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET)) == sw, 1U,
      SWS_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_update_core_clock(ctrl);

  return 0;
}

// P divides by 2, 4, 6 or 8; starts the PLL
static int prv_set_pll_p(const struct pbl_clk_controller *ctrl, uint32_t div, uint64_t rate_mhz) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  int ret;

  if (div % 2U != 0U || div > 8U || rate_mhz > SYSCLK_MAX_MHZ) {
    return -EINVAL;
  }

  ret = prv_pll_field(rcc, STM32F4_RCC_PLLCFGR_OFFSET, PLLCFGR_FIELDS, RCC_CR_PLLON,
                      RCC_PLLCFGR_PLLP_MASK, div / 2U - 1U);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(0U, RCC_CR_PLLON, rcc->base + STM32F4_RCC_CR_OFFSET);
  ret = PBL_POLL_BUSY_US((prv_getreg(rcc, STM32F4_RCC_CR_OFFSET) & RCC_CR_PLLRDY) != 0U, 1U,
                         PLLRDY_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }
  if (!s_sys_on_pll) {
    return 0;
  }

  s_sys_on_pll = false;

  return prv_set_sys_parent(ctrl, ID_PLL_P);
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  uint32_t cfgr = pbl_readl(rcc->base + STM32F4_RCC_CFGR_OFFSET);
  uint32_t pllcfgr;
  uint32_t dckcfgr;
  uint32_t div;

  if (id < STM32F4_CLK_NUM_GATES) {
    *rate_mhz = parent_mhz;
    return 0;
  }

  pllcfgr = prv_getreg(rcc, id == ID_VCO_I2S || id == ID_I2S ? STM32F4_RCC_PLLI2SCFGR_OFFSET
                                                             : STM32F4_RCC_PLLCFGR_OFFSET);

  switch (id) {
    case ID_HSI:
      *rate_mhz = STM32F4_HSI_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case ID_LSE:
      *rate_mhz = (uint64_t)LSE_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case ID_RTC:
    case ID_SYSCLK:
      *rate_mhz = parent_mhz;
      return 0;
    case ID_VCO_IN:
      div = PBL_FIELD_GET(RCC_PLLCFGR_PLLM_MASK, pllcfgr);
      if (div == 0U) {
        return -EIO;
      }
      *rate_mhz = parent_mhz / div;
      return 0;
    case ID_VCO:
      *rate_mhz = parent_mhz * PBL_FIELD_GET(RCC_PLLCFGR_PLLN_MASK, pllcfgr);
      return 0;
    case ID_PLL_P:
      *rate_mhz = parent_mhz / ((PBL_FIELD_GET(RCC_PLLCFGR_PLLP_MASK, pllcfgr) + 1U) * 2U);
      return 0;
    case ID_PLL_Q:
      div = PBL_FIELD_GET(RCC_PLLCFGR_PLLQ_MASK, pllcfgr);
      if (div == 0U) {
        return -EIO;
      }
      *rate_mhz = parent_mhz / div;
      return 0;
    case ID_VCO_I2S:
      *rate_mhz = parent_mhz * PBL_FIELD_GET(RCC_PLLI2SCFGR_N_MASK, pllcfgr);
      return 0;
    case ID_I2S:
      div = PBL_FIELD_GET(RCC_PLLI2SCFGR_R_MASK, pllcfgr);
      if (div == 0U) {
        return -EIO;
      }
      *rate_mhz = parent_mhz / div;
      return 0;
    case ID_HCLK:
      *rate_mhz = parent_mhz / prv_ahb_div(cfgr);
      return 0;
    case ID_PCLK1:
      *rate_mhz = parent_mhz / prv_apb_div(PBL_FIELD_GET(RCC_CFGR_PPRE1_MASK, cfgr));
      return 0;
    case ID_PCLK2:
      *rate_mhz = parent_mhz / prv_apb_div(PBL_FIELD_GET(RCC_CFGR_PPRE2_MASK, cfgr));
      return 0;
    case ID_TIMCLK1:
      dckcfgr = pbl_readl(rcc->base + STM32F4_RCC_DCKCFGR_OFFSET);
      *rate_mhz = parent_mhz * prv_tim_mul(PBL_FIELD_GET(RCC_CFGR_PPRE1_MASK, cfgr), dckcfgr);
      return 0;
    case ID_TIMCLK2:
      dckcfgr = pbl_readl(rcc->base + STM32F4_RCC_DCKCFGR_OFFSET);
      *rate_mhz = parent_mhz * prv_tim_mul(PBL_FIELD_GET(RCC_CFGR_PPRE2_MASK, cfgr), dckcfgr);
      return 0;
    case ID_MCO1:
      *rate_mhz = parent_mhz / prv_mco_div(PBL_FIELD_GET(RCC_CFGR_MCO1PRE_MASK, cfgr));
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  uint32_t parent_id;

  if (id < STM32F4_CLK_NUM_GATES) {
    switch (GATE_BUS(id)) {
      case BUS_APB1:
        parent_id = (APB1_TIMERS & PBL_BIT(id & 31U)) != 0U ? ID_TIMCLK1 : ID_PCLK1;
        break;
      case BUS_APB2:
        parent_id = (APB2_TIMERS & PBL_BIT(id & 31U)) != 0U ? ID_TIMCLK2 : ID_PCLK2;
        break;
      default:
        parent_id = ID_HCLK;
        break;
    }
    *parent = (struct pbl_clk)PBL_CLK(ctrl, parent_id);
    return 0;
  }

  switch (id) {
    case ID_TIMCLK1:
      parent_id = ID_PCLK1;
      break;
    case ID_TIMCLK2:
      parent_id = ID_PCLK2;
      break;
    case ID_PCLK1:
    case ID_PCLK2:
      parent_id = ID_HCLK;
      break;
    case ID_HCLK:
      parent_id = ID_SYSCLK;
      break;
    case ID_SYSCLK:
      switch (PBL_FIELD_GET(RCC_CFGR_SWS_MASK, prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET))) {
        case RCC_CFGR_SWS_HSI:
          parent_id = ID_HSI;
          break;
        case RCC_CFGR_SWS_PLL:
          parent_id = ID_PLL_P;
          break;
        default:
          return -ENOTSUP;
      }
      break;
    case ID_PLL_P:
    case ID_PLL_Q:
      parent_id = ID_VCO;
      break;
    case ID_VCO:
    case ID_VCO_I2S:
      parent_id = ID_VCO_IN;
      break;
    case ID_VCO_IN:
      // HSE not supported
      if ((prv_getreg(rcc, STM32F4_RCC_PLLCFGR_OFFSET) & RCC_PLLCFGR_PLLSRC_HSE) != 0U) {
        return -ENOTSUP;
      }
      parent_id = ID_HSI;
      break;
    case ID_RTC:
      // The LSI and the HSE not supported
      if (PBL_FIELD_GET(RCC_BDCR_RTCSEL_MASK, prv_getreg(rcc, STM32F4_RCC_BDCR_OFFSET)) !=
          RCC_BDCR_RTCSEL_LSE) {
        return -ENOTSUP;
      }
      parent_id = ID_LSE;
      break;
    case ID_I2S:
      // I2S_CKIN not supported
      if ((prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET) & RCC_CFGR_I2SSRC) != 0U) {
        return -ENOTSUP;
      }
      parent_id = ID_VCO_I2S;
      break;
    case ID_MCO1:
      switch (PBL_FIELD_GET(RCC_CFGR_MCO1_MASK, prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET))) {
        case RCC_CFGR_MCO1_HSI:
          parent_id = ID_HSI;
          break;
        case RCC_CFGR_MCO1_LSE:
          parent_id = ID_LSE;
          break;
        case RCC_CFGR_MCO1_PLL:
          parent_id = ID_PLL_P;
          break;
        default:
          // HSE not supported
          return -ENOTSUP;
      }
      break;
    default:
      return -ENOENT;
  }

  *parent = (struct pbl_clk)PBL_CLK(ctrl, parent_id);

  return 0;
}

// The selection only changes after a reset of the backup domain, which would stop the LSE and lose
// the time: it is set once, from the first boot
static int prv_set_rtc_parent(const struct pbl_clk_stm32f4 *rcc, uint32_t parent_id) {
  uint32_t cur = PBL_FIELD_GET(RCC_BDCR_RTCSEL_MASK, prv_getreg(rcc, STM32F4_RCC_BDCR_OFFSET));

  if (parent_id != ID_LSE) {
    return -EINVAL;
  }
  if (cur == RCC_BDCR_RTCSEL_LSE) {
    return 0;
  }
  if (cur != RCC_BDCR_RTCSEL_NONE) {
    return -EBUSY;
  }

  prv_backup_unlock(rcc);
  prv_modify(rcc, STM32F4_RCC_BDCR_OFFSET, RCC_BDCR_RTCSEL_MASK, RCC_BDCR_RTCSEL_LSE);

  return 0;
}

static int prv_set_mco1_parent(const struct pbl_clk_stm32f4 *rcc, uint32_t parent_id) {
  uint32_t mco1;

  switch (parent_id) {
    case ID_HSI:
      mco1 = RCC_CFGR_MCO1_HSI;
      break;
    case ID_LSE:
      mco1 = RCC_CFGR_MCO1_LSE;
      break;
    case ID_PLL_P:
      mco1 = RCC_CFGR_MCO1_PLL;
      break;
    default:
      return -EINVAL;
  }

  prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, RCC_CFGR_MCO1_MASK, mco1);

  return 0;
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);

  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  switch (id) {
    case ID_SYSCLK:
      return prv_set_sys_parent(ctrl, parent->id);
    case ID_VCO_IN:
      if (parent->id != ID_HSI) {
        return -EINVAL;
      }
      return prv_pll_field(rcc, STM32F4_RCC_PLLCFGR_OFFSET, PLLCFGR_FIELDS,
                           RCC_CR_PLLON | RCC_CR_PLLI2SON, RCC_PLLCFGR_PLLSRC_HSE, 0U);
    case ID_RTC:
      return prv_set_rtc_parent(rcc, parent->id);
    case ID_I2S:
      if (parent->id != ID_VCO_I2S) {
        return -EINVAL;
      }
      prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, RCC_CFGR_I2SSRC, 0U);
      return 0;
    case ID_MCO1:
      return prv_set_mco1_parent(rcc, parent->id);
    default:
      return -EINVAL;
  }
}

static int prv_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                        uint64_t parent_mhz) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  uint64_t mul;
  uint32_t div;
  int pre;

  if (rate_mhz == 0U || parent_mhz == 0U) {
    return -EINVAL;
  }

  if (id == ID_VCO || id == ID_VCO_I2S) {
    mul = rate_mhz / parent_mhz;
    if (rate_mhz % parent_mhz != 0U || mul < PLLN_MIN || mul > PLLN_MAX || rate_mhz < VCO_MIN_MHZ ||
        rate_mhz > VCO_MAX_MHZ) {
      return -EINVAL;
    }
    if (id == ID_VCO) {
      return prv_pll_field(rcc, STM32F4_RCC_PLLCFGR_OFFSET, PLLCFGR_FIELDS, RCC_CR_PLLON,
                           RCC_PLLCFGR_PLLN_MASK, (uint32_t)mul);
    }
    return prv_pll_field(rcc, STM32F4_RCC_PLLI2SCFGR_OFFSET, PLLI2SCFGR_FIELDS, RCC_CR_PLLI2SON,
                         RCC_PLLI2SCFGR_N_MASK, (uint32_t)mul);
  }

  if (parent_mhz % rate_mhz != 0U || parent_mhz / rate_mhz > UINT32_MAX) {
    return -EINVAL;
  }
  div = (uint32_t)(parent_mhz / rate_mhz);

  switch (id) {
    case ID_VCO_IN:
      if (div < PLLM_MIN || div > PLLM_MAX || rate_mhz < VCO_IN_MIN_MHZ ||
          rate_mhz > VCO_IN_MAX_MHZ) {
        return -EINVAL;
      }
      return prv_pll_field(rcc, STM32F4_RCC_PLLCFGR_OFFSET, PLLCFGR_FIELDS,
                           RCC_CR_PLLON | RCC_CR_PLLI2SON, RCC_PLLCFGR_PLLM_MASK, div);
    case ID_PLL_Q:
      if (div < PLLQ_MIN || div > PLLQ_MAX) {
        return -EINVAL;
      }
      return prv_pll_field(rcc, STM32F4_RCC_PLLCFGR_OFFSET, PLLCFGR_FIELDS, RCC_CR_PLLON,
                           RCC_PLLCFGR_PLLQ_MASK, div);
    case ID_PLL_P:
      return prv_set_pll_p(ctrl, div, rate_mhz);
    case ID_I2S:
      if (div < PLLI2SR_MIN || div > PLLI2SR_MAX) {
        return -EINVAL;
      }
      return prv_pll_field(rcc, STM32F4_RCC_PLLI2SCFGR_OFFSET, PLLI2SCFGR_FIELDS, RCC_CR_PLLI2SON,
                           RCC_PLLI2SCFGR_R_MASK, div);
    case ID_HCLK:
      pre = prv_ahb_pre(div);
      if (pre < 0) {
        return -EINVAL;
      }
      prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, RCC_CFGR_HPRE_MASK, (uint32_t)pre);
      prv_update_core_clock(ctrl);
      return 0;
    case ID_PCLK1:
    case ID_PCLK2:
      pre = prv_apb_pre(div);
      if (pre < 0 || rate_mhz > (id == ID_PCLK1 ? PCLK1_MAX_MHZ : PCLK2_MAX_MHZ)) {
        return -EINVAL;
      }
      prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET,
                 id == ID_PCLK1 ? RCC_CFGR_PPRE1_MASK : RCC_CFGR_PPRE2_MASK, (uint32_t)pre);
      return 0;
    default:
      return -EINVAL;
  }
}

const struct pbl_clk_controller_ops pbl_clk_stm32f4_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
  .set_rate = prv_set_rate,
};

int pbl_clk_stm32f4_init(const struct pbl_device *dev) {
  const struct pbl_clk_stm32f4 *rcc = PBL_CONTAINER_OF(dev, const struct pbl_clk_stm32f4, ctrl.dev);
  uintptr_t apb1enr = rcc->base + STM32F4_RCC_ENR_OFFSET(BUS_APB1 + 1U);

  // The PWR registers, and the regulator at scale 1 before the PLL starts
  pbl_modifyl(0U, RCC_APB1ENR_PWREN, apb1enr);
  (void)pbl_readl(apb1enr);
  pbl_modifyl(PWR_CR_VOS_MASK, PBL_FIELD_PREP(PWR_CR_VOS_MASK, PWR_CR_VOS_SCALE1),
              rcc->pwr + STM32F4_PWR_CR_OFFSET);

  return pbl_clk_assign(rcc->assigned);
}

#include PBL_DT_INSTANCES(st_stm32f42xx_rcc_clk)
