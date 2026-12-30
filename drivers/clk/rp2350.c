/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/rp2350.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_clocks.h>
#include <hardware/rp2350_reg.h>

#define MUX_TIMEOUT_US 10000U

enum rp2350_clk_src {
  SRC_XOSC,
  SRC_ROSC,
  SRC_PLL_SYS,
  SRC_PLL_USB,
  SRC_CLK_SYS,
  SRC_CLK_REF,
};

struct rp2350_aux_clk_desc {
  uint32_t ctrl_off;
  uint32_t div_off;
  uint32_t div_mask;
  uint32_t max_div;
  const enum rp2350_clk_src *parents;
  uint8_t num_parents;
};

static const enum rp2350_clk_src s_sys_aux_parents[] = {
  [CLOCKS_CLK_SYS_CTRL_AUXSRC_PLL_SYS] = SRC_PLL_SYS,
  [CLOCKS_CLK_SYS_CTRL_AUXSRC_PLL_USB] = SRC_PLL_USB,
  [CLOCKS_CLK_SYS_CTRL_AUXSRC_ROSC] = SRC_ROSC,
  [CLOCKS_CLK_SYS_CTRL_AUXSRC_XOSC] = SRC_XOSC,
};

static const enum rp2350_clk_src s_peri_parents[] = {
  [CLOCKS_CLK_PERI_CTRL_AUXSRC_CLK_SYS] = SRC_CLK_SYS,
  [CLOCKS_CLK_PERI_CTRL_AUXSRC_PLL_SYS] = SRC_PLL_SYS,
  [CLOCKS_CLK_PERI_CTRL_AUXSRC_PLL_USB] = SRC_PLL_USB,
  [CLOCKS_CLK_PERI_CTRL_AUXSRC_ROSC] = SRC_ROSC,
  [CLOCKS_CLK_PERI_CTRL_AUXSRC_XOSC] = SRC_XOSC,
};

static const enum rp2350_clk_src s_usb_adc_parents[] = {
  [CLOCKS_CLK_USB_CTRL_AUXSRC_PLL_USB] = SRC_PLL_USB,
  [CLOCKS_CLK_USB_CTRL_AUXSRC_PLL_SYS] = SRC_PLL_SYS,
  [CLOCKS_CLK_USB_CTRL_AUXSRC_ROSC] = SRC_ROSC,
  [CLOCKS_CLK_USB_CTRL_AUXSRC_XOSC] = SRC_XOSC,
};

static const struct rp2350_aux_clk_desc s_aux_clks[] = {
  [RP2350_CLK_PERI - RP2350_CLK_PERI] =
      {
        .ctrl_off = RP2350_CLOCKS_CLK_PERI_CTRL_OFFSET,
        .div_off = RP2350_CLOCKS_CLK_PERI_DIV_OFFSET,
        .div_mask = CLOCKS_CLK_PERI_DIV_INT_MASK,
        .max_div = 4U,
        .parents = s_peri_parents,
        .num_parents = PBL_ARRAY_SIZE(s_peri_parents),
      },
  [RP2350_CLK_USB - RP2350_CLK_PERI] =
      {
        .ctrl_off = RP2350_CLOCKS_CLK_USB_CTRL_OFFSET,
        .div_off = RP2350_CLOCKS_CLK_USB_DIV_OFFSET,
        .div_mask = CLOCKS_CLK_USB_DIV_INT_MASK,
        .max_div = 16U,
        .parents = s_usb_adc_parents,
        .num_parents = PBL_ARRAY_SIZE(s_usb_adc_parents),
      },
  [RP2350_CLK_ADC - RP2350_CLK_PERI] = {
    .ctrl_off = RP2350_CLOCKS_CLK_ADC_CTRL_OFFSET,
    .div_off = RP2350_CLOCKS_CLK_ADC_DIV_OFFSET,
    .div_mask = CLOCKS_CLK_ADC_DIV_INT_MASK,
    .max_div = 16U,
    .parents = s_usb_adc_parents,
    .num_parents = PBL_ARRAY_SIZE(s_usb_adc_parents),
  },
};

static const struct pbl_clk_rp2350 *prv_rp2350(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_rp2350, ctrl);
}

static struct pbl_clk prv_src_clk(const struct pbl_clk_controller *ctrl, enum rp2350_clk_src src) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);

  switch (src) {
    case SRC_XOSC:
      return clk->xosc;
    case SRC_ROSC:
      return clk->rosc;
    case SRC_PLL_SYS:
      return clk->pll_sys;
    case SRC_PLL_USB:
      return clk->pll_usb;
    case SRC_CLK_SYS:
      return (struct pbl_clk)PBL_CLK(ctrl, RP2350_CLK_SYS);
    default:
      return (struct pbl_clk)PBL_CLK(ctrl, RP2350_CLK_REF);
  }
}

static bool prv_is_aux(uint32_t id) {
  return id >= RP2350_CLK_PERI && id <= RP2350_CLK_ADC;
}

static const struct rp2350_aux_clk_desc *prv_aux_desc(uint32_t id) {
  return &s_aux_clks[id - RP2350_CLK_PERI];
}

static uint32_t prv_div_int(uint32_t reg_val, uint32_t mask, uint32_t zero_div) {
  uint32_t div = PBL_FIELD_GET(mask, reg_val);

  return (div == 0U) ? zero_div : div;
}

static int prv_wait_selected(uintptr_t reg, uint32_t mask) {
  return PBL_POLL_BUSY_US((pbl_readl(reg) & mask) != 0U, 1U, MUX_TIMEOUT_US);
}

static int prv_lookup_source(const struct pbl_clk_controller *ctrl,
                             const enum rp2350_clk_src *table, uint8_t count,
                             const struct pbl_clk *parent, uint32_t *idx_out) {
  for (uint8_t i = 0U; i < count; i++) {
    struct pbl_clk cand = prv_src_clk(ctrl, table[i]);

    if (pbl_clk_eq(parent, &cand)) {
      *idx_out = i;
      return 0;
    }
  }

  return -EINVAL;
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);
  const struct rp2350_aux_clk_desc *desc;

  if (!prv_is_aux(id)) {
    return 0;
  }

  desc = prv_aux_desc(id);
  pbl_writel(CLOCKS_CLK_CTRL_ENABLE, clk->base + RP2350_REG_ALIAS_SET + desc->ctrl_off);

  return PBL_POLL_BUSY_US((pbl_readl(clk->base + desc->ctrl_off) & CLOCKS_CLK_CTRL_ENABLED) != 0U,
                          1U, MUX_TIMEOUT_US);
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);
  const struct rp2350_aux_clk_desc *desc;

  if (!prv_is_aux(id)) {
    return 0;
  }

  desc = prv_aux_desc(id);
  pbl_writel(CLOCKS_CLK_CTRL_ENABLE, clk->base + RP2350_REG_ALIAS_CLR + desc->ctrl_off);

  return PBL_POLL_BUSY_US((pbl_readl(clk->base + desc->ctrl_off) & CLOCKS_CLK_CTRL_ENABLED) == 0U,
                          1U, MUX_TIMEOUT_US);
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);

  switch (id) {
    case RP2350_CLK_REF: {
      uint32_t sel = pbl_readl(clk->base + RP2350_CLOCKS_CLK_REF_SELECTED_OFFSET);

      if ((sel & PBL_BIT(CLOCKS_CLK_REF_CTRL_SRC_XOSC)) != 0U) {
        *parent = clk->xosc;
      } else if ((sel & PBL_BIT(CLOCKS_CLK_REF_CTRL_SRC_AUX)) != 0U) {
        *parent = clk->pll_usb;
      } else {
        *parent = clk->rosc;
      }
      return 0;
    }
    case RP2350_CLK_SYS: {
      uint32_t sel = pbl_readl(clk->base + RP2350_CLOCKS_CLK_SYS_SELECTED_OFFSET);
      uint32_t auxsrc;

      if ((sel & PBL_BIT(CLOCKS_CLK_SYS_CTRL_SRC_REF)) != 0U) {
        *parent = (struct pbl_clk)PBL_CLK(ctrl, RP2350_CLK_REF);
        return 0;
      }

      auxsrc = PBL_FIELD_GET(CLOCKS_CLK_CTRL_AUXSRC_MASK,
                             pbl_readl(clk->base + RP2350_CLOCKS_CLK_SYS_CTRL_OFFSET));
      if (auxsrc >= PBL_ARRAY_SIZE(s_sys_aux_parents)) {
        return -ENOTSUP;
      }
      *parent = prv_src_clk(ctrl, s_sys_aux_parents[auxsrc]);
      return 0;
    }
    case RP2350_CLK_PERI:
    case RP2350_CLK_USB:
    case RP2350_CLK_ADC: {
      const struct rp2350_aux_clk_desc *desc = prv_aux_desc(id);
      uint32_t auxsrc =
          PBL_FIELD_GET(CLOCKS_CLK_CTRL_AUXSRC_MASK, pbl_readl(clk->base + desc->ctrl_off));

      if (auxsrc >= desc->num_parents) {
        return -ENOTSUP;
      }
      *parent = prv_src_clk(ctrl, desc->parents[auxsrc]);
      return 0;
    }
    default:
      return -EINVAL;
  }
}

static int prv_set_ref_parent(const struct pbl_clk_controller *ctrl, const struct pbl_clk *parent) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);
  uintptr_t ctrl_reg = clk->base + RP2350_CLOCKS_CLK_REF_CTRL_OFFSET;
  uintptr_t sel_reg = clk->base + RP2350_CLOCKS_CLK_REF_SELECTED_OFFSET;
  uint32_t src;

  if (pbl_clk_eq(parent, &clk->rosc)) {
    src = CLOCKS_CLK_REF_CTRL_SRC_ROSC;
  } else if (pbl_clk_eq(parent, &clk->xosc)) {
    src = CLOCKS_CLK_REF_CTRL_SRC_XOSC;
  } else if (pbl_clk_eq(parent, &clk->pll_usb)) {
    src = CLOCKS_CLK_REF_CTRL_SRC_AUX;
    pbl_modifyl(CLOCKS_CLK_REF_CTRL_AUXSRC_MASK,
                PBL_FIELD_PREP(CLOCKS_CLK_REF_CTRL_AUXSRC_MASK, CLOCKS_CLK_REF_CTRL_AUX_PLL_USB),
                ctrl_reg);
  } else {
    return -EINVAL;
  }

  pbl_modifyl(CLOCKS_CLK_REF_CTRL_SRC_MASK, PBL_FIELD_PREP(CLOCKS_CLK_REF_CTRL_SRC_MASK, src),
              ctrl_reg);

  return prv_wait_selected(sel_reg, PBL_BIT(src));
}

static int prv_set_sys_parent(const struct pbl_clk_controller *ctrl, const struct pbl_clk *parent) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);
  uintptr_t ctrl_reg = clk->base + RP2350_CLOCKS_CLK_SYS_CTRL_OFFSET;
  uintptr_t sel_reg = clk->base + RP2350_CLOCKS_CLK_SYS_SELECTED_OFFSET;
  struct pbl_clk ref = PBL_CLK(ctrl, RP2350_CLK_REF);
  uint32_t auxsrc;
  int ret;

  if (pbl_clk_eq(parent, &ref)) {
    pbl_writel(CLOCKS_CLK_SYS_CTRL_SRC,
               clk->base + RP2350_REG_ALIAS_CLR + RP2350_CLOCKS_CLK_SYS_CTRL_OFFSET);
    return prv_wait_selected(sel_reg, PBL_BIT(CLOCKS_CLK_SYS_CTRL_SRC_REF));
  }

  ret = prv_lookup_source(ctrl, s_sys_aux_parents, PBL_ARRAY_SIZE(s_sys_aux_parents), parent,
                          &auxsrc);
  if (ret != 0) {
    return ret;
  }

  // Glitchless switch to clk_ref before changing the auxiliary mux
  pbl_writel(CLOCKS_CLK_SYS_CTRL_SRC,
             clk->base + RP2350_REG_ALIAS_CLR + RP2350_CLOCKS_CLK_SYS_CTRL_OFFSET);
  ret = prv_wait_selected(sel_reg, PBL_BIT(CLOCKS_CLK_SYS_CTRL_SRC_REF));
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(CLOCKS_CLK_CTRL_AUXSRC_MASK, PBL_FIELD_PREP(CLOCKS_CLK_CTRL_AUXSRC_MASK, auxsrc),
              ctrl_reg);
  pbl_writel(CLOCKS_CLK_SYS_CTRL_SRC,
             clk->base + RP2350_REG_ALIAS_SET + RP2350_CLOCKS_CLK_SYS_CTRL_OFFSET);

  return prv_wait_selected(sel_reg, PBL_BIT(CLOCKS_CLK_SYS_CTRL_SRC_AUX));
}

static int prv_set_aux_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                              const struct pbl_clk *parent) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);
  const struct rp2350_aux_clk_desc *desc = prv_aux_desc(id);
  uint32_t auxsrc;
  bool was_enabled;
  int ret;

  ret = prv_lookup_source(ctrl, desc->parents, desc->num_parents, parent, &auxsrc);
  if (ret != 0) {
    return ret;
  }

  was_enabled = (pbl_readl(clk->base + desc->ctrl_off) & CLOCKS_CLK_CTRL_ENABLE) != 0U;
  if (was_enabled) {
    ret = prv_disable(ctrl, id);
    if (ret != 0) {
      return ret;
    }
  }

  pbl_modifyl(CLOCKS_CLK_CTRL_AUXSRC_MASK, PBL_FIELD_PREP(CLOCKS_CLK_CTRL_AUXSRC_MASK, auxsrc),
              clk->base + desc->ctrl_off);

  return was_enabled ? prv_enable(ctrl, id) : 0;
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  switch (id) {
    case RP2350_CLK_REF:
      return prv_set_ref_parent(ctrl, parent);
    case RP2350_CLK_SYS:
      return prv_set_sys_parent(ctrl, parent);
    case RP2350_CLK_PERI:
    case RP2350_CLK_USB:
    case RP2350_CLK_ADC:
      return prv_set_aux_parent(ctrl, id, parent);
    default:
      return -EINVAL;
  }
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);

  switch (id) {
    case RP2350_CLK_REF: {
      uint32_t div = prv_div_int(pbl_readl(clk->base + RP2350_CLOCKS_CLK_REF_DIV_OFFSET),
                                 CLOCKS_CLK_REF_DIV_INT_MASK, 256U);
      *rate_mhz = parent_mhz / div;
      return 0;
    }
    case RP2350_CLK_SYS: {
      uint32_t div_reg = pbl_readl(clk->base + RP2350_CLOCKS_CLK_SYS_DIV_OFFSET);
      uint64_t div_int = PBL_FIELD_GET(CLOCKS_CLK_SYS_DIV_INT_MASK, div_reg);
      uint64_t div_frac = PBL_FIELD_GET(CLOCKS_CLK_SYS_DIV_FRAC_MASK, div_reg);
      uint64_t div_fp = (div_int == 0U ? 65536ULL : div_int) * 65536ULL + div_frac;

      *rate_mhz = (parent_mhz * 65536ULL) / div_fp;
      return 0;
    }
    case RP2350_CLK_PERI:
    case RP2350_CLK_USB:
    case RP2350_CLK_ADC: {
      const struct rp2350_aux_clk_desc *desc = prv_aux_desc(id);
      uint32_t div =
          prv_div_int(pbl_readl(clk->base + desc->div_off), desc->div_mask, desc->max_div);

      *rate_mhz = parent_mhz / div;
      return 0;
    }
    default:
      return -EINVAL;
  }
}

static int prv_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                        uint64_t parent_mhz) {
  const struct pbl_clk_rp2350 *clk = prv_rp2350(ctrl);

  if (rate_mhz == 0U || parent_mhz == 0U) {
    return -EINVAL;
  }

  switch (id) {
    case RP2350_CLK_REF: {
      uint64_t div = parent_mhz / rate_mhz;

      if (parent_mhz % rate_mhz != 0U || div == 0U || div > 256U) {
        return -EINVAL;
      }
      pbl_writel(PBL_FIELD_PREP(CLOCKS_CLK_REF_DIV_INT_MASK, div & 0xffU),
                 clk->base + RP2350_CLOCKS_CLK_REF_DIV_OFFSET);
      return 0;
    }
    case RP2350_CLK_SYS: {
      uint64_t div_fp = (parent_mhz * 65536ULL) / rate_mhz;

      if (div_fp < 65536ULL || div_fp > 0xffffffffULL) {
        return -EINVAL;
      }
      pbl_writel((uint32_t)div_fp, clk->base + RP2350_CLOCKS_CLK_SYS_DIV_OFFSET);
      return 0;
    }
    case RP2350_CLK_PERI:
    case RP2350_CLK_USB:
    case RP2350_CLK_ADC: {
      const struct rp2350_aux_clk_desc *desc = prv_aux_desc(id);
      uint64_t div = parent_mhz / rate_mhz;

      if (parent_mhz % rate_mhz != 0U || div == 0U || div > desc->max_div) {
        return -EINVAL;
      }
      pbl_writel(PBL_FIELD_PREP(desc->div_mask, div % desc->max_div), clk->base + desc->div_off);
      return 0;
    }
    default:
      return -EINVAL;
  }
}

static void prv_sys_rate_changed(struct pbl_clk_notifier *nb, uint64_t rate_mhz) {
  (void)nb;

  if (rate_mhz > 0U) {
    pbl_cycles_per_sec_set((uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ));
  }
}

const struct pbl_clk_controller_ops pbl_clk_rp2350_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
  .get_rate = prv_get_rate,
  .set_rate = prv_set_rate,
};

int pbl_clk_rp2350_init(const struct pbl_device *dev) {
  const struct pbl_clk_rp2350 *clk = PBL_CONTAINER_OF(dev, const struct pbl_clk_rp2350, ctrl.dev);
  struct pbl_clk_rp2350_state *state = clk->state;
  uint64_t rate_mhz;
  int ret;

  state->sys_nb.clk = (struct pbl_clk)PBL_CLK(&clk->ctrl, RP2350_CLK_SYS);
  state->sys_nb.fn = prv_sys_rate_changed;
  pbl_clk_notifier_register(&state->sys_nb);

  pbl_writel(PBL_FIELD_PREP(CLOCKS_CLK_REF_DIV_INT_MASK, 1U),
             clk->base + RP2350_CLOCKS_CLK_REF_DIV_OFFSET);
  pbl_writel(PBL_FIELD_PREP(CLOCKS_CLK_SYS_DIV_INT_MASK, 1U),
             clk->base + RP2350_CLOCKS_CLK_SYS_DIV_OFFSET);

  // The CPU runs from clk_sys; hold a reference so its parent stays marked busy.
  ret = pbl_clk_enable(&state->sys_nb.clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_assign(clk->assigned);
  if (ret != 0) {
    return ret;
  }

  if (pbl_clk_get_rate(&state->sys_nb.clk, &rate_mhz) == 0 && rate_mhz > 0U) {
    pbl_cycles_per_sec_set((uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ));
  }

  return 0;
}

#include PBL_DT_INSTANCES(raspberrypi_rp2350_clocks)
