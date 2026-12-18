/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/gd32e50x.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <hardware/gd32e50x_pmu.h>
#include <hardware/gd32e50x_rcu.h>

#define CLK(ctrl, id) ((struct pbl_clk)PBL_CLK(ctrl, id))

#define MHZ(n) ((uint64_t)(n) * 1000000ULL * PBL_MILLIHZ_PER_HZ)

#define SYS_MAX_MHZ  MHZ(180)
#define APB1_MAX_MHZ MHZ(90)

#define PREDV0_MAX     16U
#define PREDV1_MAX     16U
#define USBPREDV_MAX   15U
#define PLLUSB_MUL_MIN 16U
#define PLLUSB_MUL_MAX 127U

// PLLMF: 0 to 12 multiply by 2 to 14, 14 and 15 by 16, 16 to 63 by 17 to 64. 13 is 6.5.
#define PLLMF_6_5    13U
#define PLL_MUL_MAX  64U
#define PLL_MUL_NONE 15U

#define AHB_DIV_MAX 512U
#define APB_DIV_MAX 16U

// AHB dividers the system clock ramps through as it speeds up, each held for a while
#define AHB_RAMP_DIV 4U
#define AHB_RAMP_US  10U

// PLL1MF and PLL2MF: 6 to 12 multiply by 8 to 14, 14 by 16, 15 by 20. PLL2MF goes on: 16 to 62
// by 18 to 64, but 31 by 40, and 63 by 80.
#define PLL1MF_MAX 15U
#define PLL2MF_MAX 63U

#define RTC_HXTAL_DIV 128U

#define STB_TIMEOUT_US      100000U
#define LXTAL_STB_TIMEOUT_S 5U

#define FIRST_GATE GD32E50X_CLK_DMA0

struct gate {
  uint8_t reg;
  uint8_t bit;
  uint8_t bus;
  bool timer;
};

#define GATE(_name, _reg, _bit, _bus, _timer) \
  [GD32E50X_CLK_##_name - FIRST_GATE] = {     \
    .reg = GD32E50X_RCU_##_reg##_OFFSET,      \
    .bit = (_bit),                            \
    .bus = GD32E50X_CLK_##_bus,               \
    .timer = (_timer),                        \
  }

static const struct gate s_gates[] = {
  GATE(DMA0, AHBEN, 0, AHB, false),       GATE(DMA1, AHBEN, 1, AHB, false),
  GATE(CRC, AHBEN, 6, AHB, false),        GATE(EXMC, AHBEN, 8, AHB, false),
  GATE(USBHS, AHBEN, 12, AHB, false),     GATE(ULPI, AHBEN, 13, AHB, false),
  GATE(ENET, AHBEN, 14, AHB, false),      GATE(ENETTX, AHBEN, 15, AHB, false),
  GATE(ENETRX, AHBEN, 16, AHB, false),    GATE(TMU, AHBEN, 30, AHB, false),
  GATE(SQPI, AHBEN, 31, AHB, false),      GATE(AF, APB2EN, 0, APB2, false),
  GATE(GPIOA, APB2EN, 2, APB2, false),    GATE(GPIOB, APB2EN, 3, APB2, false),
  GATE(GPIOC, APB2EN, 4, APB2, false),    GATE(GPIOD, APB2EN, 5, APB2, false),
  GATE(GPIOE, APB2EN, 6, APB2, false),    GATE(GPIOF, APB2EN, 7, APB2, false),
  GATE(GPIOG, APB2EN, 8, APB2, false),    GATE(ADC0, APB2EN, 9, APB2, false),
  GATE(ADC1, APB2EN, 10, APB2, false),    GATE(TIMER0, APB2EN, 11, APB2, true),
  GATE(SPI0, APB2EN, 12, APB2, false),    GATE(TIMER7, APB2EN, 13, APB2, true),
  GATE(USART0, APB2EN, 14, APB2, false),  GATE(TIMER8, APB2EN, 19, APB2, true),
  GATE(TIMER9, APB2EN, 20, APB2, true),   GATE(TIMER10, APB2EN, 21, APB2, true),
  GATE(USART5, APB2EN, 28, APB2, false),  GATE(SHRTIMER, APB2EN, 29, APB2, false),
  GATE(CMP, APB2EN, 31, APB2, false),     GATE(TIMER1, APB1EN, 0, APB1, true),
  GATE(TIMER2, APB1EN, 1, APB1, true),    GATE(TIMER3, APB1EN, 2, APB1, true),
  GATE(TIMER4, APB1EN, 3, APB1, true),    GATE(TIMER5, APB1EN, 4, APB1, true),
  GATE(TIMER6, APB1EN, 5, APB1, true),    GATE(TIMER11, APB1EN, 6, APB1, true),
  GATE(TIMER12, APB1EN, 7, APB1, true),   GATE(TIMER13, APB1EN, 8, APB1, true),
  GATE(WWDGT, APB1EN, 11, APB1, false),   GATE(SPI1, APB1EN, 14, APB1, false),
  GATE(SPI2, APB1EN, 15, APB1, false),    GATE(USART1, APB1EN, 17, APB1, false),
  GATE(USART2, APB1EN, 18, APB1, false),  GATE(UART3, APB1EN, 19, APB1, false),
  GATE(UART4, APB1EN, 20, APB1, false),   GATE(I2C0, APB1EN, 21, APB1, false),
  GATE(I2C1, APB1EN, 22, APB1, false),    GATE(I2C2, APB1EN, 24, APB1, false),
  GATE(CAN0, APB1EN, 25, APB1, false),    GATE(CAN1, APB1EN, 26, APB1, false),
  GATE(BKPI, APB1EN, 27, APB1, false),    GATE(PMU, APB1EN, 28, APB1, false),
  GATE(DAC, APB1EN, 29, APB1, false),     GATE(CTC, ADDAPB1EN, 27, APB1, false),
  GATE(CAN2, ADDAPB1EN, 31, APB1, false),
};

static const struct pbl_clk_gd32e50x *prv_rcu(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_gd32e50x, ctrl);
}

static inline uint32_t prv_getreg(const struct pbl_clk_gd32e50x *rcu, uint32_t offset) {
  return pbl_readl(rcu->base + offset);
}

static inline void prv_modify(const struct pbl_clk_gd32e50x *rcu, uint32_t offset, uint32_t clear,
                              uint32_t set) {
  pbl_modifyl(clear, set, rcu->base + offset);
}

static const struct gate *prv_gate(uint32_t id) {
  if (id < FIRST_GATE || id - FIRST_GATE >= PBL_ARRAY_SIZE(s_gates)) {
    return nullptr;
  }

  return &s_gates[id - FIRST_GATE];
}

// AHBPSC: 0xxx divides by 1, 1000 to 1111 by 2 to 512, skipping 32
static uint32_t prv_ahb_div(const struct pbl_clk_gd32e50x *rcu) {
  uint32_t psc = PBL_FIELD_GET(RCU_CFG0_AHBPSC_MASK, prv_getreg(rcu, GD32E50X_RCU_CFG0_OFFSET));

  if ((psc & 0x8U) == 0U) {
    return 1U;
  }

  psc &= 0x7U;

  return 1U << (psc + (psc >= 4U ? 2U : 1U));
}

static int prv_set_ahb_div(const struct pbl_clk_gd32e50x *rcu, uint32_t div) {
  uint32_t psc = 0U;

  if (div > 1U) {
    uint32_t log2 = 0U;

    while ((1U << log2) < div) {
      log2++;
    }
    if ((1U << log2) != div || div > AHB_DIV_MAX || div == 32U) {
      return -EINVAL;
    }
    psc = 0x8U | (log2 - (log2 >= 6U ? 2U : 1U));
  }

  prv_modify(rcu, GD32E50X_RCU_CFG0_OFFSET, RCU_CFG0_AHBPSC_MASK,
             PBL_FIELD_PREP(RCU_CFG0_AHBPSC_MASK, psc));

  return 0;
}

static uint32_t prv_apb_mask(uint32_t id) {
  return id == GD32E50X_CLK_APB1 ? RCU_CFG0_APB1PSC_MASK : RCU_CFG0_APB2PSC_MASK;
}

// APBxPSC: 0xx divides by 1, 100 to 111 by 2 to 16
static uint32_t prv_apb_div(const struct pbl_clk_gd32e50x *rcu, uint32_t id) {
  uint32_t psc = PBL_FIELD_GET(prv_apb_mask(id), prv_getreg(rcu, GD32E50X_RCU_CFG0_OFFSET));

  return (psc & 0x4U) == 0U ? 1U : 2U << (psc & 0x3U);
}

static int prv_set_apb_div(const struct pbl_clk_gd32e50x *rcu, uint32_t id, uint32_t div) {
  uint32_t psc = 0U;

  if (div > 1U) {
    uint32_t log2 = 0U;

    while ((1U << log2) < div) {
      log2++;
    }
    if ((1U << log2) != div || div > APB_DIV_MAX) {
      return -EINVAL;
    }
    psc = 0x4U | (log2 - 1U);
  }

  prv_modify(rcu, GD32E50X_RCU_CFG0_OFFSET, prv_apb_mask(id),
             PBL_FIELD_PREP(prv_apb_mask(id), psc));

  return 0;
}

static uint32_t prv_pllmf(const struct pbl_clk_gd32e50x *rcu) {
  uint32_t cfg0 = prv_getreg(rcu, GD32E50X_RCU_CFG0_OFFSET);

  return PBL_FIELD_GET(RCU_CFG0_PLLMF_MASK, cfg0) | ((cfg0 & RCU_CFG0_PLLMF_4) != 0U ? 0x10U : 0U) |
         ((cfg0 & RCU_CFG0_PLLMF_5) != 0U ? 0x20U : 0U);
}

static uint32_t prv_sys_source(const struct pbl_clk_gd32e50x *rcu) {
  return PBL_FIELD_GET(RCU_CFG0_SCSS_MASK, prv_getreg(rcu, GD32E50X_RCU_CFG0_OFFSET));
}

static bool prv_pll_locked(const struct pbl_clk_gd32e50x *rcu) {
  uint32_t ctl = prv_getreg(rcu, GD32E50X_RCU_CTL_OFFSET);

  return (ctl & RCU_CTL_PLLEN) != 0U && (ctl & RCU_CTL_PLLSTB) != 0U;
}

static void prv_update_core_clock(const struct pbl_clk_controller *ctrl) {
  uint64_t rate_mhz;

  if (pbl_clk_get_rate(&CLK(ctrl, GD32E50X_CLK_AHB), &rate_mhz) == 0) {
    pbl_cycles_per_sec_set((uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ));
  }
}

static int prv_osc_on(const struct pbl_clk_gd32e50x *rcu, uint32_t reg, uint32_t en, uint32_t stb) {
  int ret;

  prv_modify(rcu, reg, 0U, en);

  ret = PBL_POLL_BUSY_US((prv_getreg(rcu, reg) & stb) != 0U, 10U, STB_TIMEOUT_US);
  if (ret != 0) {
    prv_modify(rcu, reg, en, 0U);
  }

  return ret;
}

static uint32_t prv_usbpredv_source(const struct pbl_clk_gd32e50x *rcu) {
  return (prv_getreg(rcu, GD32E50X_RCU_ADDCFG_OFFSET) & RCU_ADDCFG_PLLUSBPRESEL) != 0U
             ? GD32E50X_CLK_IRC48M
             : GD32E50X_CLK_HXTAL;
}

static uint32_t prv_pll12_mul(uint32_t mf) {
  switch (mf) {
    case 14U:
      return 16U;
    case 15U:
      return 20U;
    case 31U:
      return 40U;
    case 63U:
      return 80U;
    default:
      return (mf < 6U || mf == 13U) ? 0U : mf + 2U;
  }
}

static uint32_t prv_pll12_mf(const struct pbl_clk_gd32e50x *rcu, uint32_t id) {
  uint32_t cfg1 = prv_getreg(rcu, GD32E50X_RCU_CFG1_OFFSET);

  if (id == GD32E50X_CLK_PLL1) {
    return PBL_FIELD_GET(RCU_CFG1_PLL1MF_MASK, cfg1);
  }

  return PBL_FIELD_GET(RCU_CFG1_PLL2MF_MASK, cfg1) |
         ((cfg1 & RCU_CFG1_PLL2MF_4) != 0U ? 0x10U : 0U) |
         ((cfg1 & RCU_CFG1_PLL2MF_5) != 0U ? 0x20U : 0U);
}

static uint32_t prv_pll12_en(uint32_t id) {
  return id == GD32E50X_CLK_PLL1 ? RCU_CTL_PLL1EN : RCU_CTL_PLL2EN;
}

static uint32_t prv_pll12_stb(uint32_t id) {
  return id == GD32E50X_CLK_PLL1 ? RCU_CTL_PLL1STB : RCU_CTL_PLL2STB;
}

static uint32_t prv_predv0_source(const struct pbl_clk_gd32e50x *rcu) {
  return (prv_getreg(rcu, GD32E50X_RCU_CFG1_OFFSET) & RCU_CFG1_PREDV0SEL) != 0U
             ? GD32E50X_CLK_PLL1
             : GD32E50X_CLK_HXTAL;
}

static uint32_t prv_rtc_source(const struct pbl_clk_gd32e50x *rcu) {
  return PBL_FIELD_GET(RCU_BDCTL_RTCSRC_MASK, prv_getreg(rcu, GD32E50X_RCU_BDCTL_OFFSET));
}

static int prv_rtc_parent(const struct pbl_clk_gd32e50x *rcu, uint32_t *id) {
  switch (prv_rtc_source(rcu)) {
    case RCU_BDCTL_RTCSRC_LXTAL:
      *id = GD32E50X_CLK_LXTAL;
      return 0;
    case RCU_BDCTL_RTCSRC_IRC40K:
      *id = GD32E50X_CLK_IRC40K;
      return 0;
    case RCU_BDCTL_RTCSRC_HXTAL:
      *id = GD32E50X_CLK_HXTAL;
      return 0;
    default:
      return -ENOENT;
  }
}

// The backup domain, which holds LXTAL, the RTC clock and the RTC, takes no write until then
static void prv_backup_unlock(const struct pbl_clk_gd32e50x *rcu) {
  const struct gate *pmu = prv_gate(GD32E50X_CLK_PMU);

  prv_modify(rcu, pmu->reg, 0U, PBL_BIT(pmu->bit));
  (void)prv_getreg(rcu, pmu->reg);
  pbl_modifyl(0U, PMU_CTL0_BKPWEN, rcu->pmu + GD32E50X_PMU_CTL0_OFFSET);
}

static bool prv_pllusb_on(const struct pbl_clk_gd32e50x *rcu) {
  return (prv_getreg(rcu, GD32E50X_RCU_ADDCTL_OFFSET) & RCU_ADDCTL_PLLUSBEN) != 0U;
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_gd32e50x *rcu = prv_rcu(ctrl);
  const struct gate *gate;
  uint32_t parent_id;
  int ret;

  switch (id) {
    case GD32E50X_CLK_PREDV0:
      return prv_enable(ctrl, prv_predv0_source(rcu));
    case GD32E50X_CLK_PREDV1:
      return prv_enable(ctrl, GD32E50X_CLK_HXTAL);
    case GD32E50X_CLK_PLL1:
    case GD32E50X_CLK_PLL2:
      ret = prv_enable(ctrl, GD32E50X_CLK_PREDV1);
      if (ret != 0) {
        return ret;
      }
      return prv_osc_on(rcu, GD32E50X_RCU_CTL_OFFSET, prv_pll12_en(id), prv_pll12_stb(id));
    case GD32E50X_CLK_LXTAL:
      if (!pbl_clk_is_connected(&rcu->lxtal)) {
        return -ENOENT;
      }
      prv_backup_unlock(rcu);
      prv_modify(rcu, GD32E50X_RCU_BDCTL_OFFSET, 0U, RCU_BDCTL_LXTALEN);
      ret = -ETIMEDOUT;
      for (uint32_t s = 0U; ret != 0 && s < LXTAL_STB_TIMEOUT_S; s++) {
        ret = PBL_POLL_BUSY_US(
            (prv_getreg(rcu, GD32E50X_RCU_BDCTL_OFFSET) & RCU_BDCTL_LXTALSTB) != 0U, 100U,
            PBL_USEC_PER_SEC);
      }
      return ret;
    case GD32E50X_CLK_RTC:
      ret = prv_rtc_parent(rcu, &parent_id);
      if (ret != 0) {
        return ret;
      }
      ret = prv_enable(ctrl, parent_id);
      if (ret != 0) {
        return ret;
      }
      prv_backup_unlock(rcu);
      prv_modify(rcu, GD32E50X_RCU_BDCTL_OFFSET, 0U, RCU_BDCTL_RTCEN);
      return 0;
    case GD32E50X_CLK_IRC8M:
      return prv_osc_on(rcu, GD32E50X_RCU_CTL_OFFSET, RCU_CTL_IRC8MEN, RCU_CTL_IRC8MSTB);
    case GD32E50X_CLK_IRC40K:
      return prv_osc_on(rcu, GD32E50X_RCU_RSTSCK_OFFSET, RCU_RSTSCK_IRC40KEN, RCU_RSTSCK_IRC40KSTB);
    case GD32E50X_CLK_IRC48M:
      return prv_osc_on(rcu, GD32E50X_RCU_ADDCTL_OFFSET, RCU_ADDCTL_IRC48MEN, RCU_ADDCTL_IRC48MSTB);
    case GD32E50X_CLK_USBPREDV:
      return prv_enable(ctrl, prv_usbpredv_source(rcu));
    case GD32E50X_CLK_PLLUSB:
      ret = prv_enable(ctrl, GD32E50X_CLK_USBPREDV);
      if (ret != 0) {
        return ret;
      }
      return prv_osc_on(rcu, GD32E50X_RCU_ADDCTL_OFFSET, RCU_ADDCTL_PLLUSBEN, RCU_ADDCTL_PLLUSBSTB);
    case GD32E50X_CLK_HXTAL:
      if (!pbl_clk_is_connected(&rcu->hxtal)) {
        return -ENOENT;
      }
      return prv_osc_on(rcu, GD32E50X_RCU_CTL_OFFSET, RCU_CTL_HXTALEN, RCU_CTL_HXTALSTB);
    default:
      break;
  }

  gate = prv_gate(id);
  if (gate != nullptr) {
    prv_modify(rcu, gate->reg, 0U, PBL_BIT(gate->bit));
    // A peripheral takes its clock a couple of cycles after its gate opens
    (void)prv_getreg(rcu, gate->reg);
  }

  return 0;
}

// The oscillators, the PLL and PLL1 stay on: the system clock may run on them. So do LXTAL and
// the clock of the RTC, which keeps counting.
static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct gate *gate = prv_gate(id);

  if (id == GD32E50X_CLK_PLL2) {
    prv_modify(prv_rcu(ctrl), GD32E50X_RCU_CTL_OFFSET, RCU_CTL_PLL2EN, 0U);
  }

  if (id == GD32E50X_CLK_PLLUSB) {
    prv_modify(prv_rcu(ctrl), GD32E50X_RCU_ADDCTL_OFFSET, RCU_ADDCTL_PLLUSBEN, 0U);
  }

  if (gate != nullptr) {
    prv_modify(prv_rcu(ctrl), gate->reg, PBL_BIT(gate->bit), 0U);
  }

  return 0;
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_gd32e50x *rcu = prv_rcu(ctrl);
  const struct gate *gate;
  uint32_t parent_id;
  int ret;

  switch (id) {
    case GD32E50X_CLK_IRC8M:
    case GD32E50X_CLK_IRC40K:
    case GD32E50X_CLK_IRC48M:
      return -ENOENT;
    case GD32E50X_CLK_PREDV1:
      if ((prv_getreg(rcu, GD32E50X_RCU_CFG1_OFFSET) & RCU_CFG1_PLLPRESEL) != 0U) {
        return -ENOENT;
      }
      *parent = CLK(ctrl, GD32E50X_CLK_HXTAL);
      return 0;
    case GD32E50X_CLK_PLL1:
    case GD32E50X_CLK_PLL2:
      *parent = CLK(ctrl, GD32E50X_CLK_PREDV1);
      return 0;
    case GD32E50X_CLK_LXTAL:
      if (!pbl_clk_is_connected(&rcu->lxtal)) {
        return -ENOENT;
      }
      *parent = rcu->lxtal;
      return 0;
    case GD32E50X_CLK_RTC:
      ret = prv_rtc_parent(rcu, &parent_id);
      if (ret != 0) {
        return ret;
      }
      *parent = CLK(ctrl, parent_id);
      return 0;
    case GD32E50X_CLK_USBPREDV:
      if ((prv_getreg(rcu, GD32E50X_RCU_ADDCFG_OFFSET) & RCU_ADDCFG_PLLUSBPREDVSEL) != 0U) {
        return -ENOENT;
      }
      *parent = CLK(ctrl, prv_usbpredv_source(rcu));
      return 0;
    case GD32E50X_CLK_PLLUSB:
      *parent = CLK(ctrl, GD32E50X_CLK_USBPREDV);
      return 0;
    case GD32E50X_CLK_HXTAL:
      if (!pbl_clk_is_connected(&rcu->hxtal)) {
        return -ENOENT;
      }
      *parent = rcu->hxtal;
      return 0;
    case GD32E50X_CLK_PREDV0:
      if (prv_predv0_source(rcu) == GD32E50X_CLK_HXTAL &&
          (prv_getreg(rcu, GD32E50X_RCU_CFG1_OFFSET) & RCU_CFG1_PLLPRESEL) != 0U) {
        return -ENOENT;
      }
      *parent = CLK(ctrl, prv_predv0_source(rcu));
      return 0;
    case GD32E50X_CLK_PLL:
      *parent = CLK(ctrl, (prv_getreg(rcu, GD32E50X_RCU_CFG0_OFFSET) & RCU_CFG0_PLLSEL) != 0U
                              ? GD32E50X_CLK_PREDV0
                              : GD32E50X_CLK_IRC8M);
      return 0;
    case GD32E50X_CLK_SYS:
      switch (prv_sys_source(rcu)) {
        case RCU_CFG0_SCS_IRC8M:
          *parent = CLK(ctrl, GD32E50X_CLK_IRC8M);
          return 0;
        case RCU_CFG0_SCS_HXTAL:
          *parent = CLK(ctrl, GD32E50X_CLK_HXTAL);
          return 0;
        case RCU_CFG0_SCS_PLL:
          *parent = CLK(ctrl, GD32E50X_CLK_PLL);
          return 0;
        default:
          return -ENOENT;
      }
    case GD32E50X_CLK_AHB:
      *parent = CLK(ctrl, GD32E50X_CLK_SYS);
      return 0;
    case GD32E50X_CLK_APB1:
    case GD32E50X_CLK_APB2:
      *parent = CLK(ctrl, GD32E50X_CLK_AHB);
      return 0;
    default:
      break;
  }

  gate = prv_gate(id);
  if (gate == nullptr) {
    return -ENOENT;
  }
  *parent = CLK(ctrl, gate->bus);

  return 0;
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_gd32e50x *rcu = prv_rcu(ctrl);
  const struct gate *gate;
  uint32_t mf;

  switch (id) {
    case GD32E50X_CLK_IRC8M:
      *rate_mhz = (uint64_t)GD32E50X_IRC8M_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case GD32E50X_CLK_IRC40K:
      *rate_mhz = (uint64_t)GD32E50X_IRC40K_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case GD32E50X_CLK_IRC48M:
      *rate_mhz = (uint64_t)GD32E50X_IRC48M_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case GD32E50X_CLK_USBPREDV:
      *rate_mhz = parent_mhz / PBL_MAX(PBL_FIELD_GET(RCU_ADDCFG_PLLUSBPREDV_MASK,
                                                     prv_getreg(rcu, GD32E50X_RCU_ADDCFG_OFFSET)),
                                       1U);
      return 0;
    case GD32E50X_CLK_PLLUSB:
      *rate_mhz = !prv_pllusb_on(rcu)
                      ? 0U
                      : parent_mhz * PBL_FIELD_GET(RCU_ADDCFG_PLLUSBMF_MASK,
                                                   prv_getreg(rcu, GD32E50X_RCU_ADDCFG_OFFSET));
      return 0;
    case GD32E50X_CLK_PREDV0:
      *rate_mhz =
          parent_mhz /
          (PBL_FIELD_GET(RCU_CFG1_PREDV0_MASK, prv_getreg(rcu, GD32E50X_RCU_CFG1_OFFSET)) + 1U);
      return 0;
    case GD32E50X_CLK_PREDV1:
      *rate_mhz =
          parent_mhz /
          (PBL_FIELD_GET(RCU_CFG1_PREDV1_MASK, prv_getreg(rcu, GD32E50X_RCU_CFG1_OFFSET)) + 1U);
      return 0;
    case GD32E50X_CLK_PLL1:
    case GD32E50X_CLK_PLL2:
      *rate_mhz = (prv_getreg(rcu, GD32E50X_RCU_CTL_OFFSET) & prv_pll12_en(id)) == 0U
                      ? 0U
                      : parent_mhz * prv_pll12_mul(prv_pll12_mf(rcu, id));
      return 0;
    case GD32E50X_CLK_RTC:
      *rate_mhz =
          prv_rtc_source(rcu) == RCU_BDCTL_RTCSRC_HXTAL ? parent_mhz / RTC_HXTAL_DIV : parent_mhz;
      return 0;
    case GD32E50X_CLK_PLL:
      if ((prv_getreg(rcu, GD32E50X_RCU_CTL_OFFSET) & RCU_CTL_PLLEN) == 0U) {
        *rate_mhz = 0U;
        return 0;
      }
      if ((prv_getreg(rcu, GD32E50X_RCU_CFG0_OFFSET) & RCU_CFG0_PLLSEL) == 0U) {
        parent_mhz /= 2U;
      }
      mf = prv_pllmf(rcu);
      if (mf == PLLMF_6_5) {
        *rate_mhz = parent_mhz * 13U / 2U;
      } else if (mf < PLLMF_6_5) {
        *rate_mhz = parent_mhz * (mf + 2U);
      } else {
        *rate_mhz = parent_mhz * PBL_MAX(mf + 1U, 16U);
      }
      return 0;
    case GD32E50X_CLK_AHB:
      *rate_mhz = parent_mhz / prv_ahb_div(rcu);
      return 0;
    case GD32E50X_CLK_APB1:
    case GD32E50X_CLK_APB2:
      *rate_mhz = parent_mhz / prv_apb_div(rcu, id);
      return 0;
    default:
      break;
  }

  gate = prv_gate(id);
  // A timer counts twice its APB clock when that one is divided
  if (gate != nullptr && gate->timer && prv_apb_div(rcu, gate->bus) != 1U) {
    *rate_mhz = parent_mhz * 2U;
  } else {
    *rate_mhz = parent_mhz;
  }

  return 0;
}

// The PLL runs the system clock in high-drive mode only
static int prv_high_drive(const struct pbl_clk_gd32e50x *rcu) {
  uintptr_t ctl0 = rcu->pmu + GD32E50X_PMU_CTL0_OFFSET;
  uintptr_t cs0 = rcu->pmu + GD32E50X_PMU_CS0_OFFSET;
  const struct gate *pmu = prv_gate(GD32E50X_CLK_PMU);
  int ret;

  prv_modify(rcu, pmu->reg, 0U, PBL_BIT(pmu->bit));
  (void)prv_getreg(rcu, pmu->reg);

  pbl_modifyl(0U, PMU_CTL0_HDEN, ctl0);
  ret = PBL_POLL_BUSY_US((pbl_readl(cs0) & PMU_CS0_HDRF) != 0U, 10U, STB_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(0U, PMU_CTL0_HDS, ctl0);

  return PBL_POLL_BUSY_US((pbl_readl(cs0) & PMU_CS0_HDSRF) != 0U, 10U, STB_TIMEOUT_US);
}

// Switches the system clock. A faster one is taken with the AHB clock divided, which then ramps
// to its divider, and with APB1 kept within its maximum.
static int prv_sys_switch(const struct pbl_clk_controller *ctrl, uint32_t src) {
  const struct pbl_clk_gd32e50x *rcu = prv_rcu(ctrl);
  uint32_t ahb_div = prv_ahb_div(rcu);
  uint32_t parent_id;
  uint64_t rate_mhz;
  uint64_t old_mhz;
  uint32_t apb1_div;
  int ret;

  switch (src) {
    case RCU_CFG0_SCS_IRC8M:
      parent_id = GD32E50X_CLK_IRC8M;
      break;
    case RCU_CFG0_SCS_HXTAL:
      parent_id = GD32E50X_CLK_HXTAL;
      break;
    default:
      parent_id = GD32E50X_CLK_PLL;
      break;
  }

  ret = prv_enable(ctrl, parent_id);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&CLK(ctrl, parent_id), &rate_mhz);
  if (ret != 0) {
    return ret;
  }
  if (rate_mhz == 0U || rate_mhz > SYS_MAX_MHZ) {
    return -EINVAL;
  }
  ret = pbl_clk_get_rate(&CLK(ctrl, GD32E50X_CLK_SYS), &old_mhz);
  if (ret != 0) {
    return ret;
  }

  if (src == RCU_CFG0_SCS_PLL) {
    ret = prv_high_drive(rcu);
    if (ret != 0) {
      return ret;
    }
  }

  apb1_div = PBL_MAX(prv_apb_div(rcu, GD32E50X_CLK_APB1),
                     (uint32_t)PBL_DIV_ROUND_UP(rate_mhz / ahb_div, APB1_MAX_MHZ));
  ret = prv_set_apb_div(rcu, GD32E50X_CLK_APB1, apb1_div);
  if (ret != 0) {
    return ret;
  }

  if (rate_mhz > old_mhz && ahb_div < AHB_RAMP_DIV) {
    (void)prv_set_ahb_div(rcu, AHB_RAMP_DIV);
  }

  prv_modify(rcu, GD32E50X_RCU_CFG0_OFFSET, RCU_CFG0_SCS_MASK,
             PBL_FIELD_PREP(RCU_CFG0_SCS_MASK, src));
  ret = PBL_POLL_BUSY_US(prv_sys_source(rcu) == src, 10U, STB_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t div = prv_ahb_div(rcu); div > ahb_div; div /= 2U) {
    prv_update_core_clock(ctrl);
    pbl_busy_wait_us(AHB_RAMP_US);
    (void)prv_set_ahb_div(rcu, div / 2U);
  }
  prv_update_core_clock(ctrl);

  return 0;
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  const struct pbl_clk_gd32e50x *rcu = prv_rcu(ctrl);
  uint32_t src;
  bool lxtal;
  int ret;

  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  switch (id) {
    case GD32E50X_CLK_PREDV0:
      if (parent->id != GD32E50X_CLK_HXTAL && parent->id != GD32E50X_CLK_PLL1) {
        return -EINVAL;
      }
      if (prv_sys_source(rcu) == RCU_CFG0_SCS_PLL) {
        return -EBUSY;
      }
      prv_modify(rcu, GD32E50X_RCU_CFG1_OFFSET, RCU_CFG1_PREDV0SEL | RCU_CFG1_PLLPRESEL,
                 parent->id == GD32E50X_CLK_PLL1 ? RCU_CFG1_PREDV0SEL : 0U);
      return 0;
    case GD32E50X_CLK_RTC:
      switch (parent->id) {
        case GD32E50X_CLK_LXTAL:
          src = RCU_BDCTL_RTCSRC_LXTAL;
          break;
        case GD32E50X_CLK_IRC40K:
          src = RCU_BDCTL_RTCSRC_IRC40K;
          break;
        case GD32E50X_CLK_HXTAL:
          src = RCU_BDCTL_RTCSRC_HXTAL;
          break;
        default:
          return -EINVAL;
      }
      if (prv_rtc_source(rcu) == src) {
        return 0;
      }
      if (ctrl->use_counts[GD32E50X_CLK_RTC] > 0U) {
        return -EBUSY;
      }
      prv_backup_unlock(rcu);
      // A selected source only changes with a reset of the backup domain, which stops LXTAL
      if (prv_rtc_source(rcu) != RCU_BDCTL_RTCSRC_NONE) {
        lxtal = (prv_getreg(rcu, GD32E50X_RCU_BDCTL_OFFSET) & RCU_BDCTL_LXTALEN) != 0U;
        prv_modify(rcu, GD32E50X_RCU_BDCTL_OFFSET, 0U, RCU_BDCTL_BKPRST);
        prv_modify(rcu, GD32E50X_RCU_BDCTL_OFFSET, RCU_BDCTL_BKPRST, 0U);
        if (lxtal) {
          ret = prv_enable(ctrl, GD32E50X_CLK_LXTAL);
          if (ret != 0) {
            return ret;
          }
        }
      }
      prv_modify(rcu, GD32E50X_RCU_BDCTL_OFFSET, RCU_BDCTL_RTCSRC_MASK,
                 PBL_FIELD_PREP(RCU_BDCTL_RTCSRC_MASK, src));
      return 0;
    case GD32E50X_CLK_USBPREDV:
      if (parent->id != GD32E50X_CLK_HXTAL && parent->id != GD32E50X_CLK_IRC48M) {
        return -EINVAL;
      }
      if (prv_pllusb_on(rcu)) {
        return -EBUSY;
      }
      prv_modify(rcu, GD32E50X_RCU_ADDCFG_OFFSET,
                 RCU_ADDCFG_PLLUSBPREDVSEL | RCU_ADDCFG_PLLUSBPRESEL,
                 parent->id == GD32E50X_CLK_IRC48M ? RCU_ADDCFG_PLLUSBPRESEL : 0U);
      return 0;
    case GD32E50X_CLK_PLL:
      if (parent->id != GD32E50X_CLK_IRC8M && parent->id != GD32E50X_CLK_PREDV0) {
        return -EINVAL;
      }
      if (prv_sys_source(rcu) == RCU_CFG0_SCS_PLL) {
        return -EBUSY;
      }
      // The source only changes with the PLL off
      prv_modify(rcu, GD32E50X_RCU_CTL_OFFSET, RCU_CTL_PLLEN, 0U);
      prv_modify(rcu, GD32E50X_RCU_CFG0_OFFSET, RCU_CFG0_PLLSEL,
                 parent->id == GD32E50X_CLK_PREDV0 ? RCU_CFG0_PLLSEL : 0U);
      return 0;
    case GD32E50X_CLK_SYS:
      switch (parent->id) {
        case GD32E50X_CLK_IRC8M:
          rcu->state->sys_on_pll = false;
          return prv_sys_switch(ctrl, RCU_CFG0_SCS_IRC8M);
        case GD32E50X_CLK_HXTAL:
          rcu->state->sys_on_pll = false;
          return prv_sys_switch(ctrl, RCU_CFG0_SCS_HXTAL);
        case GD32E50X_CLK_PLL:
          // Assigned parents come before assigned rates: the rate of the PLL starts it, then
          // switches
          if (!prv_pll_locked(rcu)) {
            rcu->state->sys_on_pll = true;
            return 0;
          }
          return prv_sys_switch(ctrl, RCU_CFG0_SCS_PLL);
        default:
          return -EINVAL;
      }
    default:
      return -EINVAL;
  }
}

// Configures the PLL for the rate, then starts it. The PLL must not run the system clock.
static int prv_pll_set_rate(const struct pbl_clk_controller *ctrl, uint64_t rate_mhz,
                            uint64_t src_mhz) {
  const struct pbl_clk_gd32e50x *rcu = prv_rcu(ctrl);
  uint32_t cfg0 = prv_getreg(rcu, GD32E50X_RCU_CFG0_OFFSET);
  uint64_t mul;
  uint32_t mf;
  int ret;

  if ((cfg0 & RCU_CFG0_PLLSEL) == 0U) {
    src_mhz /= 2U;
  }

  if (src_mhz == 0U || rate_mhz > SYS_MAX_MHZ || rate_mhz % src_mhz != 0U) {
    return -EINVAL;
  }
  mul = rate_mhz / src_mhz;
  if (mul < 2U || mul > PLL_MUL_MAX || mul == PLL_MUL_NONE) {
    return -EINVAL;
  }

  if (prv_sys_source(rcu) == RCU_CFG0_SCS_PLL) {
    return -EBUSY;
  }

  ret = prv_enable(ctrl, (cfg0 & RCU_CFG0_PLLSEL) != 0U ? GD32E50X_CLK_PREDV0 : GD32E50X_CLK_IRC8M);
  if (ret != 0) {
    return ret;
  }

  mf = (uint32_t)mul - (mul <= 14U ? 2U : mul == 16U ? 2U : 1U);

  prv_modify(rcu, GD32E50X_RCU_CTL_OFFSET, RCU_CTL_PLLEN, 0U);
  prv_modify(rcu, GD32E50X_RCU_CFG0_OFFSET,
             RCU_CFG0_PLLMF_MASK | RCU_CFG0_PLLMF_4 | RCU_CFG0_PLLMF_5,
             PBL_FIELD_PREP(RCU_CFG0_PLLMF_MASK, mf & 0xfU) |
                 ((mf & 0x10U) != 0U ? RCU_CFG0_PLLMF_4 : 0U) |
                 ((mf & 0x20U) != 0U ? RCU_CFG0_PLLMF_5 : 0U));

  return prv_osc_on(rcu, GD32E50X_RCU_CTL_OFFSET, RCU_CTL_PLLEN, RCU_CTL_PLLSTB);
}

// Configures PLL1 or PLL2 for the rate, then starts it. PLL1 must not run the system clock.
static int prv_pll12_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                              uint64_t src_mhz) {
  const struct pbl_clk_gd32e50x *rcu = prv_rcu(ctrl);
  uint32_t mf_max = id == GD32E50X_CLK_PLL1 ? PLL1MF_MAX : PLL2MF_MAX;
  uint32_t mf = 0U;
  int ret;

  if (src_mhz == 0U || rate_mhz % src_mhz != 0U) {
    return -EINVAL;
  }

  while (mf <= mf_max && prv_pll12_mul(mf) != rate_mhz / src_mhz) {
    mf++;
  }

  if (mf > mf_max) {
    return -EINVAL;
  }

  if (id == GD32E50X_CLK_PLL1 && prv_predv0_source(rcu) == GD32E50X_CLK_PLL1 &&
      prv_sys_source(rcu) == RCU_CFG0_SCS_PLL) {
    return -EBUSY;
  }

  ret = prv_enable(ctrl, GD32E50X_CLK_PREDV1);
  if (ret != 0) {
    return ret;
  }

  prv_modify(rcu, GD32E50X_RCU_CTL_OFFSET, prv_pll12_en(id), 0U);

  if (id == GD32E50X_CLK_PLL1) {
    prv_modify(rcu, GD32E50X_RCU_CFG1_OFFSET, RCU_CFG1_PLL1MF_MASK,
               PBL_FIELD_PREP(RCU_CFG1_PLL1MF_MASK, mf));
  } else {
    prv_modify(rcu, GD32E50X_RCU_CFG1_OFFSET,
               RCU_CFG1_PLL2MF_MASK | RCU_CFG1_PLL2MF_4 | RCU_CFG1_PLL2MF_5,
               PBL_FIELD_PREP(RCU_CFG1_PLL2MF_MASK, mf & 0xfU) |
                   ((mf & 0x10U) != 0U ? RCU_CFG1_PLL2MF_4 : 0U) |
                   ((mf & 0x20U) != 0U ? RCU_CFG1_PLL2MF_5 : 0U));
  }

  return prv_osc_on(rcu, GD32E50X_RCU_CTL_OFFSET, prv_pll12_en(id), prv_pll12_stb(id));
}

static int prv_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                        uint64_t parent_mhz) {
  const struct pbl_clk_gd32e50x *rcu = prv_rcu(ctrl);
  uint64_t div;
  int ret;

  if (rate_mhz == 0U) {
    return -EINVAL;
  }

  switch (id) {
    case GD32E50X_CLK_PREDV0:
      if (parent_mhz % rate_mhz != 0U || parent_mhz / rate_mhz > PREDV0_MAX) {
        return -EINVAL;
      }
      if (prv_sys_source(rcu) == RCU_CFG0_SCS_PLL) {
        return -EBUSY;
      }
      // The divider only changes with the PLL off
      prv_modify(rcu, GD32E50X_RCU_CTL_OFFSET, RCU_CTL_PLLEN, 0U);
      prv_modify(rcu, GD32E50X_RCU_CFG1_OFFSET, RCU_CFG1_PREDV0_MASK,
                 PBL_FIELD_PREP(RCU_CFG1_PREDV0_MASK, (uint32_t)(parent_mhz / rate_mhz) - 1U));
      return 0;
    case GD32E50X_CLK_PREDV1:
      if (parent_mhz % rate_mhz != 0U || parent_mhz / rate_mhz > PREDV1_MAX) {
        return -EINVAL;
      }
      // The divider only changes with PLL1 and PLL2 off
      if ((prv_getreg(rcu, GD32E50X_RCU_CTL_OFFSET) & (RCU_CTL_PLL1EN | RCU_CTL_PLL2EN)) != 0U) {
        return -EBUSY;
      }
      prv_modify(rcu, GD32E50X_RCU_CFG1_OFFSET, RCU_CFG1_PREDV1_MASK,
                 PBL_FIELD_PREP(RCU_CFG1_PREDV1_MASK, (uint32_t)(parent_mhz / rate_mhz) - 1U));
      return 0;
    case GD32E50X_CLK_PLL1:
    case GD32E50X_CLK_PLL2:
      return prv_pll12_set_rate(ctrl, id, rate_mhz, parent_mhz);
    case GD32E50X_CLK_USBPREDV:
      if (parent_mhz % rate_mhz != 0U || parent_mhz / rate_mhz > USBPREDV_MAX) {
        return -EINVAL;
      }
      if (prv_pllusb_on(rcu)) {
        return -EBUSY;
      }
      prv_modify(rcu, GD32E50X_RCU_ADDCFG_OFFSET, RCU_ADDCFG_PLLUSBPREDV_MASK,
                 PBL_FIELD_PREP(RCU_ADDCFG_PLLUSBPREDV_MASK, (uint32_t)(parent_mhz / rate_mhz)));
      return 0;
    case GD32E50X_CLK_PLLUSB:
      if (parent_mhz == 0U || rate_mhz % parent_mhz != 0U ||
          rate_mhz / parent_mhz < PLLUSB_MUL_MIN || rate_mhz / parent_mhz > PLLUSB_MUL_MAX) {
        return -EINVAL;
      }
      if (prv_pllusb_on(rcu)) {
        return -EBUSY;
      }
      prv_modify(rcu, GD32E50X_RCU_ADDCFG_OFFSET, RCU_ADDCFG_PLLUSBMF_MASK,
                 PBL_FIELD_PREP(RCU_ADDCFG_PLLUSBMF_MASK, (uint32_t)(rate_mhz / parent_mhz)));
      return 0;
    case GD32E50X_CLK_PLL:
      ret = prv_pll_set_rate(ctrl, rate_mhz, parent_mhz);
      if (ret == 0 && rcu->state->sys_on_pll) {
        rcu->state->sys_on_pll = false;
        ret = prv_sys_switch(ctrl, RCU_CFG0_SCS_PLL);
      }
      return ret;
    case GD32E50X_CLK_AHB:
      if (parent_mhz % rate_mhz != 0U) {
        return -EINVAL;
      }
      div = parent_mhz / rate_mhz;
      // APB1 follows, and may go over its maximum
      if (rate_mhz / prv_apb_div(rcu, GD32E50X_CLK_APB1) > APB1_MAX_MHZ) {
        return -EINVAL;
      }
      ret = prv_set_ahb_div(rcu, (uint32_t)PBL_MIN(div, AHB_DIV_MAX + 1U));
      if (ret == 0) {
        prv_update_core_clock(ctrl);
      }
      return ret;
    case GD32E50X_CLK_APB1:
    case GD32E50X_CLK_APB2:
      if (parent_mhz % rate_mhz != 0U || (id == GD32E50X_CLK_APB1 && rate_mhz > APB1_MAX_MHZ)) {
        return -EINVAL;
      }
      div = parent_mhz / rate_mhz;
      return prv_set_apb_div(rcu, id, (uint32_t)PBL_MIN(div, APB_DIV_MAX + 1U));
    default:
      return -EINVAL;
  }
}

const struct pbl_clk_controller_ops pbl_clk_gd32e50x_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
  .set_rate = prv_set_rate,
};

int pbl_clk_gd32e50x_init(const struct pbl_device *dev) {
  const struct pbl_clk_gd32e50x *rcu =
      PBL_CONTAINER_OF(dev, const struct pbl_clk_gd32e50x, ctrl.dev);

  return pbl_clk_assign(rcu->assigned);
}

#include PBL_DT_INSTANCES(gd_gd32e507_rcu)
