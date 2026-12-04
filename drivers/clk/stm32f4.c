/* SPDX-FileCopyrightText: 2026 Yusuf Sevim */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/stm32f4.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <dt-bindings/clock/stm32fx-clock.h>
#include <hardware/stm32f4_flash.h>
#include <hardware/stm32f4_pwr.h>
#include <hardware/stm32f4_rcc.h>

// Bus clocks
#define ID_HSI    STM32F4_CLK_ID(1, CLK_HSI)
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
#define ID_COUNT   STM32F4_CLK_ID(1, CLK_PLL_Q + 1)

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
#define PLLCFGR_FIELDS                                                                             \
  (STM32F4_RCC_PLLCFGR_PLLM_MASK | STM32F4_RCC_PLLCFGR_PLLN_MASK | STM32F4_RCC_PLLCFGR_PLLP_MASK | \
   STM32F4_RCC_PLLCFGR_PLLSRC_HSE | STM32F4_RCC_PLLCFGR_PLLQ_MASK)
#define PLLI2SCFGR_FIELDS (STM32F4_RCC_PLLI2SCFGR_N_MASK | STM32F4_RCC_PLLI2SCFGR_R_MASK)

// One flash wait state per 20 MHz (1.8 V to 2.1 V range)
#define FLASH_WS_MHZ MHZ(20)

struct pbl_clk_stm32f4 {
  struct pbl_clk_controller ctrl;
  uintptr_t base;
  uintptr_t pwr;
  const struct pbl_clk_assigned *assigned;
};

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

// Always running
static bool prv_is_bus_clk(uint32_t id) {
  return id == ID_HSI || id == ID_SYSCLK || id == ID_HCLK || id == ID_PCLK1 || id == ID_PCLK2 ||
         id == ID_TIMCLK1 || id == ID_TIMCLK2 || (id >= ID_VCO_IN && id <= ID_PLL_Q);
}

static uintptr_t prv_enr(const struct pbl_clk_stm32f4 *rcc, uint32_t id) {
  uint32_t bus = GATE_BUS(id);

  // APB1ENR follows a reserved word
  return rcc->base + STM32F4_RCC_ENR_OFFSET(bus >= BUS_APB1 ? bus + 1U : bus);
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  uintptr_t enr;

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

  if (id >= STM32F4_CLK_NUM_GATES) {
    return prv_is_bus_clk(id) ? 0 : -ENOTSUP;
  }

  enr = prv_enr(rcc, id);
  pbl_writel(pbl_readl(enr) & ~PBL_BIT(id & 31U), enr);

  return 0;
}

static uint32_t prv_ahb_div(uint32_t cfgr) {
  uint32_t hpre = PBL_FIELD_GET(STM32F4_RCC_CFGR_HPRE_MASK, cfgr);

  if (hpre < 8U) {
    return 1U;
  }
  // 2 to 16, then 64 to 512
  return 1U << (hpre - 7U + (hpre >= 12U ? 1U : 0U));
}

static uint32_t prv_apb_div(uint32_t ppre) {
  return ppre < 4U ? 1U : 1U << (ppre - 3U);
}

// The HPRE field of a division, or -EINVAL
static int prv_ahb_pre(uint32_t div) {
  if (div == 1U) {
    return 0;
  }
  for (uint32_t hpre = 8U; hpre <= 15U; hpre++) {
    if (prv_ahb_div(PBL_FIELD_PREP(STM32F4_RCC_CFGR_HPRE_MASK, hpre)) == div) {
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

  if ((dckcfgr & STM32F4_RCC_DCKCFGR_TIMPRE) != 0U) {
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

// Caches on, prefetch off
static void prv_set_flash(uint32_t ws) {
  pbl_writel(STM32F4_FLASH_ACR_ICEN | STM32F4_FLASH_ACR_DCEN |
                 PBL_FIELD_PREP(STM32F4_FLASH_ACR_LATENCY_MASK, ws),
             STM32F4_FLASH_IF_BASE + STM32F4_FLASH_ACR_OFFSET);
}

// Divides the APB clocks down to their maximums at a system clock rate
static void prv_limit_apb(const struct pbl_clk_stm32f4 *rcc, uint64_t sys_mhz) {
  uint32_t cfgr = prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET);
  uint64_t hclk_mhz = sys_mhz / prv_ahb_div(cfgr);
  uint32_t div1 = prv_apb_div(PBL_FIELD_GET(STM32F4_RCC_CFGR_PPRE1_MASK, cfgr));
  uint32_t div2 = prv_apb_div(PBL_FIELD_GET(STM32F4_RCC_CFGR_PPRE2_MASK, cfgr));

  while (hclk_mhz > PCLK1_MAX_MHZ * div1 && div1 < 16U) {
    div1 *= 2U;
  }
  while (hclk_mhz > PCLK2_MAX_MHZ * div2 && div2 < 16U) {
    div2 *= 2U;
  }

  prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, STM32F4_RCC_CFGR_PPRE1_MASK,
             (uint32_t)prv_apb_pre(div1));
  prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, STM32F4_RCC_CFGR_PPRE2_MASK,
             (uint32_t)prv_apb_pre(div2));
}

static int prv_set_sys_parent(const struct pbl_clk_controller *ctrl, uint32_t parent_id) {
  const struct pbl_clk_stm32f4 *rcc = prv_rcc(ctrl);
  uint64_t rate_mhz;
  uint32_t sw;
  uint32_t ws;
  bool slower;
  int ret;

  switch (parent_id) {
    case ID_HSI:
      sw = STM32F4_RCC_CFGR_SWS_HSI;
      break;
    case ID_PLL_P:
      sw = STM32F4_RCC_CFGR_SWS_PLL;
      // Switched once PLL P's rate starts the PLL
      if ((prv_getreg(rcc, STM32F4_RCC_CR_OFFSET) & STM32F4_RCC_CR_PLLRDY) == 0U) {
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

  // Wait states for the system clock, which HCLK does not exceed
  ws = (uint32_t)((rate_mhz - 1U) / FLASH_WS_MHZ);
  slower = ws < PBL_FIELD_GET(STM32F4_FLASH_ACR_LATENCY_MASK,
                              pbl_readl(STM32F4_FLASH_IF_BASE + STM32F4_FLASH_ACR_OFFSET));
  if (!slower) {
    prv_set_flash(ws);
  }
  prv_limit_apb(rcc, rate_mhz);

  prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, STM32F4_RCC_CFGR_SW_MASK, sw);
  while (PBL_FIELD_GET(STM32F4_RCC_CFGR_SWS_MASK, prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET)) != sw) {
  }

  if (slower) {
    prv_set_flash(ws);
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

  ret = prv_pll_field(rcc, STM32F4_RCC_PLLCFGR_OFFSET, PLLCFGR_FIELDS, STM32F4_RCC_CR_PLLON,
                      STM32F4_RCC_PLLCFGR_PLLP_MASK, div / 2U - 1U);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(0U, STM32F4_RCC_CR_PLLON, rcc->base + STM32F4_RCC_CR_OFFSET);
  while ((prv_getreg(rcc, STM32F4_RCC_CR_OFFSET) & STM32F4_RCC_CR_PLLRDY) == 0U) {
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
    case ID_SYSCLK:
      *rate_mhz = parent_mhz;
      return 0;
    case ID_VCO_IN:
      div = PBL_FIELD_GET(STM32F4_RCC_PLLCFGR_PLLM_MASK, pllcfgr);
      if (div == 0U) {
        return -EIO;
      }
      *rate_mhz = parent_mhz / div;
      return 0;
    case ID_VCO:
      *rate_mhz = parent_mhz * PBL_FIELD_GET(STM32F4_RCC_PLLCFGR_PLLN_MASK, pllcfgr);
      return 0;
    case ID_PLL_P:
      *rate_mhz = parent_mhz / ((PBL_FIELD_GET(STM32F4_RCC_PLLCFGR_PLLP_MASK, pllcfgr) + 1U) * 2U);
      return 0;
    case ID_PLL_Q:
      div = PBL_FIELD_GET(STM32F4_RCC_PLLCFGR_PLLQ_MASK, pllcfgr);
      if (div == 0U) {
        return -EIO;
      }
      *rate_mhz = parent_mhz / div;
      return 0;
    case ID_VCO_I2S:
      *rate_mhz = parent_mhz * PBL_FIELD_GET(STM32F4_RCC_PLLI2SCFGR_N_MASK, pllcfgr);
      return 0;
    case ID_I2S:
      div = PBL_FIELD_GET(STM32F4_RCC_PLLI2SCFGR_R_MASK, pllcfgr);
      if (div == 0U) {
        return -EIO;
      }
      *rate_mhz = parent_mhz / div;
      return 0;
    case ID_HCLK:
      *rate_mhz = parent_mhz / prv_ahb_div(cfgr);
      return 0;
    case ID_PCLK1:
      *rate_mhz = parent_mhz / prv_apb_div(PBL_FIELD_GET(STM32F4_RCC_CFGR_PPRE1_MASK, cfgr));
      return 0;
    case ID_PCLK2:
      *rate_mhz = parent_mhz / prv_apb_div(PBL_FIELD_GET(STM32F4_RCC_CFGR_PPRE2_MASK, cfgr));
      return 0;
    case ID_TIMCLK1:
      dckcfgr = pbl_readl(rcc->base + STM32F4_RCC_DCKCFGR_OFFSET);
      *rate_mhz =
          parent_mhz * prv_tim_mul(PBL_FIELD_GET(STM32F4_RCC_CFGR_PPRE1_MASK, cfgr), dckcfgr);
      return 0;
    case ID_TIMCLK2:
      dckcfgr = pbl_readl(rcc->base + STM32F4_RCC_DCKCFGR_OFFSET);
      *rate_mhz =
          parent_mhz * prv_tim_mul(PBL_FIELD_GET(STM32F4_RCC_CFGR_PPRE2_MASK, cfgr), dckcfgr);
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
      switch (PBL_FIELD_GET(STM32F4_RCC_CFGR_SWS_MASK, prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET))) {
        case STM32F4_RCC_CFGR_SWS_HSI:
          parent_id = ID_HSI;
          break;
        case STM32F4_RCC_CFGR_SWS_PLL:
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
      if ((prv_getreg(rcc, STM32F4_RCC_PLLCFGR_OFFSET) & STM32F4_RCC_PLLCFGR_PLLSRC_HSE) != 0U) {
        return -ENOTSUP;
      }
      parent_id = ID_HSI;
      break;
    case ID_I2S:
      // I2S_CKIN not supported
      if ((prv_getreg(rcc, STM32F4_RCC_CFGR_OFFSET) & STM32F4_RCC_CFGR_I2SSRC) != 0U) {
        return -ENOTSUP;
      }
      parent_id = ID_VCO_I2S;
      break;
    default:
      return -ENOENT;
  }

  *parent = (struct pbl_clk)PBL_CLK(ctrl, parent_id);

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
                           STM32F4_RCC_CR_PLLON | STM32F4_RCC_CR_PLLI2SON,
                           STM32F4_RCC_PLLCFGR_PLLSRC_HSE, 0U);
    case ID_I2S:
      if (parent->id != ID_VCO_I2S) {
        return -EINVAL;
      }
      prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, STM32F4_RCC_CFGR_I2SSRC, 0U);
      return 0;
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
      return prv_pll_field(rcc, STM32F4_RCC_PLLCFGR_OFFSET, PLLCFGR_FIELDS, STM32F4_RCC_CR_PLLON,
                           STM32F4_RCC_PLLCFGR_PLLN_MASK, (uint32_t)mul);
    }
    return prv_pll_field(rcc, STM32F4_RCC_PLLI2SCFGR_OFFSET, PLLI2SCFGR_FIELDS,
                         STM32F4_RCC_CR_PLLI2SON, STM32F4_RCC_PLLI2SCFGR_N_MASK, (uint32_t)mul);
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
                           STM32F4_RCC_CR_PLLON | STM32F4_RCC_CR_PLLI2SON,
                           STM32F4_RCC_PLLCFGR_PLLM_MASK, div);
    case ID_PLL_Q:
      if (div < PLLQ_MIN || div > PLLQ_MAX) {
        return -EINVAL;
      }
      return prv_pll_field(rcc, STM32F4_RCC_PLLCFGR_OFFSET, PLLCFGR_FIELDS, STM32F4_RCC_CR_PLLON,
                           STM32F4_RCC_PLLCFGR_PLLQ_MASK, div);
    case ID_PLL_P:
      return prv_set_pll_p(ctrl, div, rate_mhz);
    case ID_I2S:
      if (div < PLLI2SR_MIN || div > PLLI2SR_MAX) {
        return -EINVAL;
      }
      return prv_pll_field(rcc, STM32F4_RCC_PLLI2SCFGR_OFFSET, PLLI2SCFGR_FIELDS,
                           STM32F4_RCC_CR_PLLI2SON, STM32F4_RCC_PLLI2SCFGR_R_MASK, div);
    case ID_HCLK:
      pre = prv_ahb_pre(div);
      if (pre < 0) {
        return -EINVAL;
      }
      prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET, STM32F4_RCC_CFGR_HPRE_MASK, (uint32_t)pre);
      prv_update_core_clock(ctrl);
      return 0;
    case ID_PCLK1:
    case ID_PCLK2:
      pre = prv_apb_pre(div);
      if (pre < 0 || rate_mhz > (id == ID_PCLK1 ? PCLK1_MAX_MHZ : PCLK2_MAX_MHZ)) {
        return -EINVAL;
      }
      prv_modify(rcc, STM32F4_RCC_CFGR_OFFSET,
                 id == ID_PCLK1 ? STM32F4_RCC_CFGR_PPRE1_MASK : STM32F4_RCC_CFGR_PPRE2_MASK,
                 (uint32_t)pre);
      return 0;
    default:
      return -EINVAL;
  }
}

static const struct pbl_clk_controller_ops s_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
  .set_rate = prv_set_rate,
};

static int prv_init(const struct pbl_device *dev) {
  const struct pbl_clk_stm32f4 *rcc = PBL_CONTAINER_OF(dev, const struct pbl_clk_stm32f4, ctrl.dev);
  uintptr_t apb1enr = rcc->base + STM32F4_RCC_ENR_OFFSET(BUS_APB1 + 1U);

  // The regulator at scale 1 before the PLL starts
  pbl_modifyl(0U, STM32F4_RCC_APB1ENR_PWREN, apb1enr);
  (void)pbl_readl(apb1enr);
  pbl_modifyl(STM32F4_PWR_CR_VOS_MASK,
              PBL_FIELD_PREP(STM32F4_PWR_CR_VOS_MASK, STM32F4_PWR_CR_VOS_SCALE1),
              rcc->pwr + STM32F4_PWR_CR_OFFSET);

  return pbl_clk_assign(rcc->assigned);
}

#define PBL_CLK_STM32F4_DEFINE(sym, _name, _base, _pwr, ...)                                 \
  extern const struct pbl_clk_controller sym;                                                \
  PBL_CLK_CONTROLLER_STATE_DEFINE(sym, ID_COUNT);                                            \
  PBL_CLK_ASSIGNED_DEFINE(sym##_assigned, __VA_ARGS__);                                      \
  PBL_DEVICE_INSTANCE(sym, struct pbl_clk_stm32f4, struct pbl_clk_controller, ctrl) {        \
    .ctrl = PBL_CLK_CONTROLLER_INIT(sym, _name, prv_init, nullptr, &s_ops), .base = (_base), \
    .pwr = (_pwr), .assigned = sym##_assigned,                                               \
  }

#include PBL_DT_INSTANCES(st_stm32f42xx_rcc)
