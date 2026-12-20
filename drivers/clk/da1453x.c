/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/da1453x.h>
#include <pbl/drivers/syscon.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/da1453x_anamisc.h>
#include <hardware/da1453x_crg.h>
#include <hardware/da1453x_crg_aon.h>

#define CLK(ctrl, id) ((struct pbl_clk)PBL_CLK(ctrl, id))

#define HZ(n) ((uint64_t)(n) * PBL_MILLIHZ_PER_HZ)

// HCLK, PCLK and Timer0 divide by 1, 2, 4 or 8
#define DIV_LOG2_MAX 3U

// The crystal settles in a few milliseconds
#define XTAL32M_TIMEOUT_US 100000U
#define TIM_UP_TIMEOUT_US  10000U

// Cycles of the measured oscillator a calibration counts the crystal over: some 7 ms of the RCX
#define CAL_CYCLES     100U
#define CAL_TIMEOUT_US 50000U
// The crystal halved clocks the reference counter
#define CAL_REF_HZ (DA1453X_XTAL32M_HZ / 2U)

static const struct pbl_clk_da1453x *prv_crg(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_da1453x, ctrl);
}

static inline uint16_t prv_read(const struct pbl_clk_da1453x *crg, uint32_t offset) {
  return pbl_readw(crg->base + offset);
}

static void prv_modify(const struct pbl_clk_da1453x *crg, uint32_t offset, uint16_t clear,
                       uint16_t set) {
  pbl_irq_lock();
  pbl_modifyw(clear, set, crg->base + offset);
  pbl_irq_unlock();
}

static uint16_t prv_gate(uint32_t id) {
  switch (id) {
    case DA1453X_CLK_UART1:
      return CRG_CLK_PER_UART1_ENABLE;
    case DA1453X_CLK_UART2:
      return CRG_CLK_PER_UART2_ENABLE;
    case DA1453X_CLK_SPI:
      return CRG_CLK_PER_SPI_ENABLE;
    case DA1453X_CLK_I2C:
      return CRG_CLK_PER_I2C_ENABLE;
    case DA1453X_CLK_TMR:
      return CRG_CLK_PER_TMR_ENABLE;
    default:
      return 0U;
  }
}

// The register and field of a divider by a power of two
static bool prv_div_field(uint32_t id, uint32_t *offset, uint16_t *mask) {
  switch (id) {
    case DA1453X_CLK_HCLK:
      *offset = DA1453X_CRG_CLK_AMBA_OFFSET;
      *mask = CRG_CLK_AMBA_HCLK_DIV_MASK;
      return true;
    case DA1453X_CLK_PCLK:
      *offset = DA1453X_CRG_CLK_AMBA_OFFSET;
      *mask = CRG_CLK_AMBA_PCLK_DIV_MASK;
      return true;
    case DA1453X_CLK_TMR:
      *offset = DA1453X_CRG_CLK_PER_OFFSET;
      *mask = CRG_CLK_PER_TMR_DIV_MASK;
      return true;
    default:
      return false;
  }
}

static void prv_update_core_clock(const struct pbl_clk_controller *ctrl) {
  uint64_t rate_mhz;

  if (pbl_clk_get_rate(&CLK(ctrl, DA1453X_CLK_HCLK), &rate_mhz) == 0) {
    pbl_cycles_per_sec_set((uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ));
  }
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_da1453x *crg = prv_crg(ctrl);
  uint16_t gate = prv_gate(id);

  if (gate != 0U) {
    prv_modify(crg, DA1453X_CRG_CLK_PER_OFFSET, 0U, gate);
    return 0;
  }

  if (id == DA1453X_CLK_RCX) {
    // Its bias from the reference voltage, as the calibration wants
    int ret = pbl_syscon_update_bits(crg->crg_aon, DA1453X_CRG_AON_GP_DATA_OFFSET,
                                     CRG_AON_GP_DATA_FORCE_RCX_VREF | CRG_AON_GP_DATA_FORCE_RCX_VDD,
                                     CRG_AON_GP_DATA_FORCE_RCX_VREF);

    if (ret != 0) {
      return ret;
    }
    prv_modify(crg, DA1453X_CRG_CLK_RCX_OFFSET, 0U, CRG_CLK_RCX_ENABLE);
    return 0;
  }

  if (id == DA1453X_CLK_LP) {
    prv_modify(crg, DA1453X_CRG_PMU_CTRL_OFFSET, CRG_PMU_CTRL_TIM_SLEEP, 0U);
    return PBL_POLL_BUSY_US(
        (prv_read(crg, DA1453X_CRG_SYS_STAT_OFFSET) & CRG_SYS_STAT_TIM_IS_UP) != 0U, 10U,
        TIM_UP_TIMEOUT_US);
  }

  return 0;
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_da1453x *crg = prv_crg(ctrl);
  uint16_t gate = prv_gate(id);

  if (gate != 0U) {
    prv_modify(crg, DA1453X_CRG_CLK_PER_OFFSET, gate, 0U);
  } else if (id == DA1453X_CLK_LP) {
    prv_modify(crg, DA1453X_CRG_PMU_CTRL_OFFSET, 0U, CRG_PMU_CTRL_TIM_SLEEP);
  } else if (id == DA1453X_CLK_RCX) {
    prv_modify(crg, DA1453X_CRG_CLK_RCX_OFFSET, CRG_CLK_RCX_ENABLE, 0U);
  }

  return 0;
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_da1453x *crg = prv_crg(ctrl);
  uint16_t clk_ctrl = prv_read(crg, DA1453X_CRG_CLK_CTRL_OFFSET);

  switch (id) {
    case DA1453X_CLK_SYS:
      switch (PBL_FIELD_GET(CRG_CLK_CTRL_SYS_CLK_SEL_MASK, clk_ctrl)) {
        case CRG_CLK_CTRL_SYS_CLK_SEL_XTAL32M:
          *parent = CLK(ctrl, DA1453X_CLK_XTAL32M);
          return 0;
        case CRG_CLK_CTRL_SYS_CLK_SEL_RC32M:
          *parent = CLK(ctrl, DA1453X_CLK_RC32M);
          return 0;
        default:
          return -ENOENT;
      }
    case DA1453X_CLK_HCLK:
    case DA1453X_CLK_UART1:
    case DA1453X_CLK_UART2:
    case DA1453X_CLK_SPI:
    case DA1453X_CLK_I2C:
    case DA1453X_CLK_TMR:
      *parent = CLK(ctrl, DA1453X_CLK_SYS);
      return 0;
    case DA1453X_CLK_PCLK:
      *parent = CLK(ctrl, DA1453X_CLK_HCLK);
      return 0;
    case DA1453X_CLK_LP:
      switch (PBL_FIELD_GET(CRG_CLK_CTRL_LP_CLK_SEL_MASK, clk_ctrl)) {
        case CRG_CLK_CTRL_LP_CLK_SEL_RC32K:
          *parent = CLK(ctrl, DA1453X_CLK_RC32K);
          return 0;
        case CRG_CLK_CTRL_LP_CLK_SEL_RCX:
          *parent = CLK(ctrl, DA1453X_CLK_RCX);
          return 0;
        default:
          return -ENOENT;
      }
    default:
      return -ENOENT;
  }
}

// Both RC oscillators drift with temperature, and the RC32K runs at 512 kHz while the system is up
static int prv_calibrate(const struct pbl_clk_da1453x *crg, uint32_t sel, uint64_t *rate_mhz) {
  uint32_t sel_reg;
  uint32_t lo;
  uint32_t hi;
  uint32_t ref;
  int ret;

  if ((prv_read(crg, DA1453X_CRG_CLK_CTRL_OFFSET) & CRG_CLK_CTRL_RUNNING_AT_XTAL32M) == 0U) {
    return -EAGAIN;
  }

  ret = pbl_syscon_write(crg->anamisc, DA1453X_ANAMISC_CLK_REF_CNT_OFFSET, CAL_CYCLES);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_syscon_write(crg->anamisc, DA1453X_ANAMISC_CLK_REF_SEL_OFFSET,
                         PBL_FIELD_PREP(ANAMISC_CLK_REF_SEL_REF_CLK_SEL_MASK, sel) |
                             ANAMISC_CLK_REF_SEL_REF_CAL_START);
  if (ret != 0) {
    return ret;
  }

  ret = PBL_POLL_BUSY_US(
      pbl_syscon_read(crg->anamisc, DA1453X_ANAMISC_CLK_REF_SEL_OFFSET, &sel_reg) != 0 ||
          (sel_reg & ANAMISC_CLK_REF_SEL_REF_CAL_START) == 0U,
      100U, CAL_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_syscon_read(crg->anamisc, DA1453X_ANAMISC_CLK_REF_VAL_L_OFFSET, &lo);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_syscon_read(crg->anamisc, DA1453X_ANAMISC_CLK_REF_VAL_H_OFFSET, &hi);
  if (ret != 0) {
    return ret;
  }

  ref = (hi << 16) | (lo & 0xffffU);
  if (ref == 0U) {
    return -EIO;
  }

  *rate_mhz = PBL_DIV_ROUND_CLOSEST(HZ(CAL_REF_HZ) * CAL_CYCLES, ref);

  return 0;
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_da1453x *crg = prv_crg(ctrl);
  uint32_t offset;
  uint16_t mask;

  switch (id) {
    case DA1453X_CLK_RC32M:
      *rate_mhz = HZ(DA1453X_RC32M_HZ);
      return 0;
    case DA1453X_CLK_XTAL32M:
      *rate_mhz = HZ(DA1453X_XTAL32M_HZ);
      return 0;
    case DA1453X_CLK_RC32K:
      return prv_calibrate(crg, ANAMISC_CLK_REF_SEL_RC32K, rate_mhz);
    case DA1453X_CLK_RCX:
      return prv_calibrate(crg, ANAMISC_CLK_REF_SEL_RCX, rate_mhz);
    case DA1453X_CLK_SYS:
      *rate_mhz = parent_mhz / 2U;
      return 0;
    default:
      if (prv_div_field(id, &offset, &mask)) {
        *rate_mhz = parent_mhz >> PBL_FIELD_GET(mask, prv_read(crg, offset));
      } else {
        *rate_mhz = parent_mhz;
      }
      return 0;
  }
}

static int prv_sys_to_xtal32m(const struct pbl_clk_da1453x *crg) {
  const uint16_t ready = CRG_SYS_STAT_XTAL32M_SETTLED | CRG_SYS_STAT_XTAL32M_TRIM_READY;
  int ret;

  ret = PBL_POLL_BUSY_US((prv_read(crg, DA1453X_CRG_SYS_STAT_OFFSET) & ready) == ready, 100U,
                         XTAL32M_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_modify(crg, DA1453X_CRG_CLK_CTRL_OFFSET, CRG_CLK_CTRL_SYS_CLK_SEL_MASK,
             PBL_FIELD_PREP(CRG_CLK_CTRL_SYS_CLK_SEL_MASK, CRG_CLK_CTRL_SYS_CLK_SEL_XTAL32M));

  return PBL_POLL_BUSY_US(
      (prv_read(crg, DA1453X_CRG_CLK_CTRL_OFFSET) & CRG_CLK_CTRL_RUNNING_AT_XTAL32M) != 0U, 1U,
      XTAL32M_TIMEOUT_US);
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  const struct pbl_clk_da1453x *crg = prv_crg(ctrl);
  uint16_t sel;
  int ret;

  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  switch (id) {
    case DA1453X_CLK_SYS:
      if (parent->id == DA1453X_CLK_XTAL32M) {
        ret = prv_sys_to_xtal32m(crg);
      } else if (parent->id == DA1453X_CLK_RC32M) {
        prv_modify(crg, DA1453X_CRG_CLK_CTRL_OFFSET, CRG_CLK_CTRL_SYS_CLK_SEL_MASK,
                   PBL_FIELD_PREP(CRG_CLK_CTRL_SYS_CLK_SEL_MASK, CRG_CLK_CTRL_SYS_CLK_SEL_RC32M));
        ret = 0;
      } else {
        return -EINVAL;
      }
      prv_update_core_clock(ctrl);
      return ret;
    case DA1453X_CLK_LP:
      if (parent->id == DA1453X_CLK_RC32K) {
        sel = CRG_CLK_CTRL_LP_CLK_SEL_RC32K;
      } else if (parent->id == DA1453X_CLK_RCX) {
        sel = CRG_CLK_CTRL_LP_CLK_SEL_RCX;
      } else {
        return -EINVAL;
      }
      prv_modify(crg, DA1453X_CRG_CLK_CTRL_OFFSET, CRG_CLK_CTRL_LP_CLK_SEL_MASK,
                 (uint16_t)PBL_FIELD_PREP(CRG_CLK_CTRL_LP_CLK_SEL_MASK, sel));
      return 0;
    default:
      return -EINVAL;
  }
}

static int prv_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                        uint64_t parent_mhz) {
  const struct pbl_clk_da1453x *crg = prv_crg(ctrl);
  uint32_t offset;
  uint16_t mask;

  if (!prv_div_field(id, &offset, &mask) || rate_mhz == 0U) {
    return -EINVAL;
  }

  for (uint32_t log2 = 0U; log2 <= DIV_LOG2_MAX; log2++) {
    if ((parent_mhz >> log2) == rate_mhz && (rate_mhz << log2) == parent_mhz) {
      prv_modify(crg, offset, mask, (uint16_t)PBL_FIELD_PREP(mask, log2));
      if (id == DA1453X_CLK_HCLK) {
        prv_update_core_clock(ctrl);
      }
      return 0;
    }
  }

  return -EINVAL;
}

const struct pbl_clk_controller_ops pbl_clk_da1453x_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
  .set_rate = prv_set_rate,
};

int pbl_clk_da1453x_init(const struct pbl_device *dev) {
  const struct pbl_clk_da1453x *crg = PBL_CONTAINER_OF(dev, const struct pbl_clk_da1453x, ctrl.dev);

  return pbl_clk_assign(crg->assigned);
}

#include PBL_DT_INSTANCES(renesas_da14535_crg)
