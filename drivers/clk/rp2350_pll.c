/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/rp2350_pll.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_pll.h>
#include <hardware/rp2350_reg.h>

#define PLL_TIMEOUT_US  10000U
#define PLL_REF_MIN_MHZ PBL_MHZ_TO_MILLIHZ(5)
#define PLL_VCO_MIN_MHZ PBL_MHZ_TO_MILLIHZ(750)
#define PLL_VCO_MAX_MHZ PBL_MHZ_TO_MILLIHZ(1600)
#define PLL_REFDIV_MAX  63U
#define PLL_FBDIV_MIN   16U
#define PLL_FBDIV_MAX   320U
#define PLL_POSTDIV_MAX 7U

static const struct pbl_clk_rp2350_pll *prv_pll(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_rp2350_pll, ctrl);
}

static bool prv_pll_ready(uintptr_t base) {
  return (pbl_readl(base + RP2350_PLL_CS_OFFSET) & PLL_CS_LOCK) != 0U &&
         (pbl_readl(base + RP2350_PLL_PWR_OFFSET) &
          (PLL_PWR_PD | PLL_PWR_VCOPD | PLL_PWR_POSTDIVPD)) == 0U;
}

// Prefer the highest valid VCO (lowest jitter, matching the Pico SDK)
static int prv_find_dividers(uint64_t parent_mhz, uint64_t rate_mhz, uint32_t *out_refdiv,
                             uint32_t *out_fbdiv, uint32_t *out_pd1, uint32_t *out_pd2) {
  uint64_t best_vco = 0U;

  for (uint32_t refdiv = 1U; refdiv <= PLL_REFDIV_MAX; refdiv++) {
    uint64_t ref_mhz;

    if (parent_mhz % refdiv != 0U) {
      continue;
    }
    ref_mhz = parent_mhz / refdiv;
    if (ref_mhz < PLL_REF_MIN_MHZ) {
      break;
    }

    for (uint32_t pd1 = PLL_POSTDIV_MAX; pd1 >= 1U; pd1--) {
      for (uint32_t pd2 = pd1; pd2 >= 1U; pd2--) {
        uint64_t vco_mhz = rate_mhz * pd1 * pd2;
        uint64_t fbdiv;

        if (vco_mhz <= best_vco || vco_mhz < PLL_VCO_MIN_MHZ || vco_mhz > PLL_VCO_MAX_MHZ) {
          continue;
        }
        if (vco_mhz % ref_mhz != 0U) {
          continue;
        }
        fbdiv = vco_mhz / ref_mhz;
        if (fbdiv >= PLL_FBDIV_MIN && fbdiv <= PLL_FBDIV_MAX) {
          best_vco = vco_mhz;
          *out_refdiv = refdiv;
          *out_fbdiv = (uint32_t)fbdiv;
          *out_pd1 = pd1;
          *out_pd2 = pd2;
        }
      }
    }
    if (best_vco != 0U) {
      return 0;
    }
  }

  return (best_vco != 0U) ? 0 : -EINVAL;
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  if (id != 0U) {
    return -EINVAL;
  }

  *parent = prv_pll(ctrl)->parent;

  return 0;
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_rp2350_pll *pll = prv_pll(ctrl);
  uint32_t cs;
  uint32_t fbdiv;
  uint32_t prim;
  uint32_t refdiv;
  uint32_t pd1;
  uint32_t pd2;

  if (id != 0U) {
    return -EINVAL;
  }

  if (!prv_pll_ready(pll->base)) {
    *rate_mhz = 0U;
    return 0;
  }

  cs = pbl_readl(pll->base + RP2350_PLL_CS_OFFSET);
  fbdiv = PBL_FIELD_GET(PLL_FBDIV_INT_MASK, pbl_readl(pll->base + RP2350_PLL_FBDIV_INT_OFFSET));
  prim = pbl_readl(pll->base + RP2350_PLL_PRIM_OFFSET);
  refdiv = PBL_FIELD_GET(PLL_CS_REFDIV_MASK, cs);
  pd1 = PBL_FIELD_GET(PLL_PRIM_POSTDIV1_MASK, prim);
  pd2 = PBL_FIELD_GET(PLL_PRIM_POSTDIV2_MASK, prim);
  if (refdiv == 0U || pd1 == 0U || pd2 == 0U) {
    return -EIO;
  }

  *rate_mhz = (parent_mhz / refdiv) * fbdiv / (pd1 * pd2);

  return 0;
}

static int prv_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                        uint64_t parent_mhz) {
  const struct pbl_clk_rp2350_pll *pll = prv_pll(ctrl);
  uint32_t refdiv;
  uint32_t fbdiv;
  uint32_t pd1;
  uint32_t pd2;
  uint32_t prim;
  int ret;

  if (id != 0U) {
    return -EINVAL;
  }

  if (rate_mhz == 0U || parent_mhz == 0U) {
    return -EINVAL;
  }

  ret = prv_find_dividers(parent_mhz, rate_mhz, &refdiv, &fbdiv, &pd1, &pd2);
  if (ret != 0) {
    return ret;
  }

  prim = PBL_FIELD_PREP(PLL_PRIM_POSTDIV1_MASK, pd1) | PBL_FIELD_PREP(PLL_PRIM_POSTDIV2_MASK, pd2);

  if (prv_pll_ready(pll->base) &&
      PBL_FIELD_GET(PLL_CS_REFDIV_MASK, pbl_readl(pll->base + RP2350_PLL_CS_OFFSET)) == refdiv &&
      PBL_FIELD_GET(PLL_FBDIV_INT_MASK, pbl_readl(pll->base + RP2350_PLL_FBDIV_INT_OFFSET)) ==
          fbdiv &&
      (pbl_readl(pll->base + RP2350_PLL_PRIM_OFFSET) &
       (PLL_PRIM_POSTDIV1_MASK | PLL_PRIM_POSTDIV2_MASK)) == prim) {
    return 0;
  }

  if (ctrl->use_counts[0] > 0U) {
    return -EBUSY;
  }

  ret = pbl_reset_reset(&pll->rst);
  if (ret != 0) {
    return ret;
  }

  pbl_writel(refdiv, pll->base + RP2350_PLL_CS_OFFSET);
  pbl_writel(fbdiv, pll->base + RP2350_PLL_FBDIV_INT_OFFSET);
  pbl_writel(PLL_PWR_PD | PLL_PWR_VCOPD, pll->base + RP2350_REG_ALIAS_CLR + RP2350_PLL_PWR_OFFSET);

  ret = PBL_POLL_BUSY_US((pbl_readl(pll->base + RP2350_PLL_CS_OFFSET) & PLL_CS_LOCK) != 0U, 1U,
                         PLL_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  pbl_writel(prim, pll->base + RP2350_PLL_PRIM_OFFSET);
  pbl_writel(PLL_PWR_POSTDIVPD, pll->base + RP2350_REG_ALIAS_CLR + RP2350_PLL_PWR_OFFSET);

  return 0;
}

const struct pbl_clk_controller_ops pbl_clk_rp2350_pll_ops = {
  .get_parent = prv_get_parent,
  .get_rate = prv_get_rate,
  .set_rate = prv_set_rate,
};

int pbl_clk_rp2350_pll_init(const struct pbl_device *dev) {
  const struct pbl_clk_rp2350_pll *pll =
      PBL_CONTAINER_OF(dev, const struct pbl_clk_rp2350_pll, ctrl.dev);

  return pbl_clk_assign(pll->assigned);
}

#include PBL_DT_INSTANCES(raspberrypi_rp2350_pll)
