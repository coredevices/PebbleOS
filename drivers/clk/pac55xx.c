/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/pac55xx.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/pac55xx_scc.h>

#define CLK(ctrl, id) ((struct pbl_clk)PBL_CLK(ctrl, id))

#define MHZ(n) ((uint64_t)(n) * 1000000ULL * PBL_MILLIHZ_PER_HZ)

#define SCLK_MAX_MHZ MHZ(300)
#define HCLK_MAX_MHZ MHZ(150)
#define ACLK_MAX_MHZ MHZ(300)
#define PCLK_MAX_MHZ MHZ(150)

#define DIV_MAX 8U

#define PLL_IN_MIN_HZ       1000000U
#define PLL_IN_MAX_HZ       50000000U
#define PLL_VCO_MIN_HZ      200000000U
#define PLL_VCO_MAX_HZ      400000000U
#define PLL_OUT_MIN_HZ      62500000U
#define PLL_OUT_MAX_HZ      300000000U
#define PLL_INDIV_MAX       15U
#define PLL_FBDIV_MIN       4U
#define PLL_FBDIV_MAX       16383U
#define PLL_OUTDIV_MAX      3U
#define PLL_LOCK_TIMEOUT_US 10000U

static const struct pbl_clk_pac55xx *prv_scc(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_pac55xx, ctrl);
}

static inline uint32_t prv_ccsctl(const struct pbl_clk_pac55xx *scc) {
  return pbl_readl(scc->base + PAC55XX_SCC_CCSCTL_OFFSET);
}

static inline uint32_t prv_pllctl(const struct pbl_clk_pac55xx *scc) {
  return pbl_readl(scc->base + PAC55XX_SCC_CCSPLLCTL_OFFSET);
}

static uint32_t prv_div_mask(uint32_t id) {
  switch (id) {
    case PAC55XX_CLK_HCLK:
      return SCC_CCSCTL_HCLKDIV_MASK;
    case PAC55XX_CLK_ACLK:
      return SCC_CCSCTL_ACLKDIV_MASK;
    default:
      return SCC_CCSCTL_PCLKDIV_MASK;
  }
}

static uint64_t prv_max_mhz(uint32_t id) {
  switch (id) {
    case PAC55XX_CLK_HCLK:
      return HCLK_MAX_MHZ;
    case PAC55XX_CLK_ACLK:
      return ACLK_MAX_MHZ;
    default:
      return PCLK_MAX_MHZ;
  }
}

static uint32_t prv_div(const struct pbl_clk_pac55xx *scc, uint32_t id) {
  return PBL_FIELD_GET(prv_div_mask(id), prv_ccsctl(scc)) + 1U;
}

static void prv_set_div(const struct pbl_clk_pac55xx *scc, uint32_t id, uint32_t div) {
  pbl_modifyl(prv_div_mask(id), PBL_FIELD_PREP(prv_div_mask(id), div - 1U),
              scc->base + PAC55XX_SCC_CCSCTL_OFFSET);
}

static bool prv_sclk_on_pll(const struct pbl_clk_pac55xx *scc) {
  return (prv_ccsctl(scc) & SCC_CCSCTL_SCLKMUXSEL) != 0U;
}

static bool prv_pll_locked(const struct pbl_clk_pac55xx *scc) {
  uint32_t pllctl = prv_pllctl(scc);

  return (pllctl & SCC_CCSPLLCTL_PLLEN) != 0U && (pllctl & SCC_CCSPLLCTL_PLLLOCK) != 0U;
}

static void prv_update_core_clock(const struct pbl_clk_controller *ctrl) {
  uint64_t rate_mhz;

  if (pbl_clk_get_rate(&CLK(ctrl, PAC55XX_CLK_HCLK), &rate_mhz) == 0) {
    pbl_cycles_per_sec_set((uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ));
  }
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_pac55xx *scc = prv_scc(ctrl);

  switch (id) {
    case PAC55XX_CLK_FRCLK:
      switch (PBL_FIELD_GET(SCC_CCSCTL_FRCLKMUXSEL_MASK, prv_ccsctl(scc))) {
        case SCC_CCSCTL_FRCLKMUXSEL_ROSC:
          *parent = CLK(ctrl, PAC55XX_CLK_ROSC);
          return 0;
        case SCC_CCSCTL_FRCLKMUXSEL_CLKREF:
          *parent = CLK(ctrl, PAC55XX_CLK_CLKREF);
          return 0;
        case SCC_CCSCTL_FRCLKMUXSEL_EXTCLK:
          if (!pbl_clk_is_connected(&scc->extclk)) {
            return -ENOENT;
          }
          *parent = scc->extclk;
          return 0;
        default:
          return -ENOENT;
      }
    case PAC55XX_CLK_PLL:
      *parent = CLK(ctrl, PAC55XX_CLK_FRCLK);
      return 0;
    case PAC55XX_CLK_SCLK:
      *parent = CLK(ctrl, prv_sclk_on_pll(scc) ? PAC55XX_CLK_PLL : PAC55XX_CLK_FRCLK);
      return 0;
    case PAC55XX_CLK_HCLK:
    case PAC55XX_CLK_ACLK:
      *parent = CLK(ctrl, PAC55XX_CLK_SCLK);
      return 0;
    case PAC55XX_CLK_PCLK:
      *parent = CLK(ctrl, PAC55XX_CLK_HCLK);
      return 0;
    default:
      return -ENOENT;
  }
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_pac55xx *scc = prv_scc(ctrl);
  uint32_t pllctl;

  switch (id) {
    case PAC55XX_CLK_ROSC:
      *rate_mhz = (uint64_t)PAC55XX_ROSC_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case PAC55XX_CLK_CLKREF:
      *rate_mhz = (uint64_t)PAC55XX_CLKREF_HZ * PBL_MILLIHZ_PER_HZ;
      return 0;
    case PAC55XX_CLK_PLL:
      pllctl = prv_pllctl(scc);
      if ((pllctl & SCC_CCSPLLCTL_PLLEN) == 0U) {
        *rate_mhz = 0U;
      } else if ((pllctl & SCC_CCSPLLCTL_PLLBP) != 0U) {
        *rate_mhz = parent_mhz;
      } else {
        uint32_t indiv = PBL_FIELD_GET(SCC_CCSPLLCTL_PLLINDIV_MASK, pllctl);

        if (indiv == 0U) {
          return -EIO;
        }
        *rate_mhz = parent_mhz * PBL_FIELD_GET(SCC_CCSPLLCTL_PLLFBDIV_MASK, pllctl) / indiv >>
                    PBL_FIELD_GET(SCC_CCSPLLCTL_PLLOUTDIV_MASK, pllctl);
      }
      return 0;
    case PAC55XX_CLK_HCLK:
    case PAC55XX_CLK_ACLK:
    case PAC55XX_CLK_PCLK:
      *rate_mhz = parent_mhz / prv_div(scc, id);
      return 0;
    default:
      *rate_mhz = parent_mhz;
      return 0;
  }
}

// Switches SCLK, raising the HCLK divider first when the new rate would take HCLK over its
// maximum. ACLK and PCLK stay within theirs: SCLK and HCLK share those.
static int prv_sclk_switch(const struct pbl_clk_controller *ctrl, bool pll) {
  const struct pbl_clk_pac55xx *scc = prv_scc(ctrl);
  uint64_t rate_mhz;
  uint32_t hdiv;
  int ret;

  ret = pbl_clk_get_rate(&CLK(ctrl, pll ? PAC55XX_CLK_PLL : PAC55XX_CLK_FRCLK), &rate_mhz);
  if (ret != 0) {
    return ret;
  }
  if (rate_mhz == 0U || rate_mhz > SCLK_MAX_MHZ) {
    return -EINVAL;
  }

  hdiv =
      PBL_MAX(prv_div(scc, PAC55XX_CLK_HCLK), (uint32_t)PBL_DIV_ROUND_UP(rate_mhz, HCLK_MAX_MHZ));
  if (hdiv > DIV_MAX) {
    return -EINVAL;
  }
  prv_set_div(scc, PAC55XX_CLK_HCLK, hdiv);

  pbl_modifyl(SCC_CCSCTL_SCLKMUXSEL, pll ? SCC_CCSCTL_SCLKMUXSEL : 0U,
              scc->base + PAC55XX_SCC_CCSCTL_OFFSET);
  prv_update_core_clock(ctrl);

  return 0;
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  const struct pbl_clk_pac55xx *scc = prv_scc(ctrl);
  uint32_t sel;

  switch (id) {
    case PAC55XX_CLK_FRCLK:
      if (parent->ctrl == ctrl && parent->id == PAC55XX_CLK_ROSC) {
        sel = SCC_CCSCTL_FRCLKMUXSEL_ROSC;
      } else if (parent->ctrl == ctrl && parent->id == PAC55XX_CLK_CLKREF) {
        sel = SCC_CCSCTL_FRCLKMUXSEL_CLKREF;
      } else if (pbl_clk_is_connected(&scc->extclk) && pbl_clk_eq(parent, &scc->extclk)) {
        sel = SCC_CCSCTL_FRCLKMUXSEL_EXTCLK;
      } else {
        return -EINVAL;
      }
      // FRCLK feeds the PLL: it changes with SCLK on FRCLK only
      if (prv_sclk_on_pll(scc)) {
        return -EBUSY;
      }
      pbl_modifyl(SCC_CCSCTL_FRCLKMUXSEL_MASK, PBL_FIELD_PREP(SCC_CCSCTL_FRCLKMUXSEL_MASK, sel),
                  scc->base + PAC55XX_SCC_CCSCTL_OFFSET);
      prv_update_core_clock(ctrl);
      return 0;
    case PAC55XX_CLK_SCLK:
      if (parent->ctrl != ctrl) {
        return -EINVAL;
      }
      if (parent->id == PAC55XX_CLK_FRCLK) {
        scc->state->sclk_on_pll = false;
        return prv_sclk_switch(ctrl, false);
      }
      if (parent->id != PAC55XX_CLK_PLL) {
        return -EINVAL;
      }
      // Assigned parents come before assigned rates: the rate of the PLL starts it, then switches
      if (!prv_pll_locked(scc)) {
        scc->state->sclk_on_pll = true;
        return 0;
      }
      return prv_sclk_switch(ctrl, true);
    default:
      return -EINVAL;
  }
}

// Configures the PLL for the rate, with the largest input to the phase detector, then starts it.
// The PLL must not run SCLK.
static int prv_pll_set_rate(const struct pbl_clk_pac55xx *scc, uint64_t rate_mhz,
                            uint64_t src_mhz) {
  uint32_t rate_hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
  uint32_t src_hz = (uint32_t)(src_mhz / PBL_MILLIHZ_PER_HZ);

  if (rate_hz < PLL_OUT_MIN_HZ || rate_hz > PLL_OUT_MAX_HZ || src_hz == 0U ||
      (uint64_t)rate_hz * PBL_MILLIHZ_PER_HZ != rate_mhz) {
    return -EINVAL;
  }

  if (prv_sclk_on_pll(scc)) {
    return -EBUSY;
  }

  for (uint32_t outdiv = 0U; outdiv <= PLL_OUTDIV_MAX; outdiv++) {
    uint64_t vco_hz = (uint64_t)rate_hz << outdiv;

    if (vco_hz < PLL_VCO_MIN_HZ || vco_hz > PLL_VCO_MAX_HZ) {
      continue;
    }

    for (uint32_t indiv = 1U; indiv <= PLL_INDIV_MAX; indiv++) {
      uint32_t in_hz = src_hz / indiv;
      uint64_t fbdiv;

      if (src_hz % indiv != 0U || in_hz < PLL_IN_MIN_HZ || in_hz > PLL_IN_MAX_HZ ||
          vco_hz % in_hz != 0U) {
        continue;
      }
      fbdiv = vco_hz / in_hz;
      if (fbdiv < PLL_FBDIV_MIN || fbdiv > PLL_FBDIV_MAX) {
        continue;
      }

      pbl_modifyl(SCC_CCSPLLCTL_PLLEN, 0U, scc->base + PAC55XX_SCC_CCSPLLCTL_OFFSET);
      pbl_writel(PBL_FIELD_PREP(SCC_CCSPLLCTL_PLLFBDIV_MASK, (uint32_t)fbdiv) |
                     PBL_FIELD_PREP(SCC_CCSPLLCTL_PLLINDIV_MASK, indiv) |
                     PBL_FIELD_PREP(SCC_CCSPLLCTL_PLLOUTDIV_MASK, outdiv),
                 scc->base + PAC55XX_SCC_CCSPLLCTL_OFFSET);
      pbl_modifyl(0U, SCC_CCSPLLCTL_PLLEN, scc->base + PAC55XX_SCC_CCSPLLCTL_OFFSET);

      return PBL_POLL_BUSY_US(prv_pll_locked(scc), 10U, PLL_LOCK_TIMEOUT_US);
    }
  }

  return -EINVAL;
}

static int prv_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                        uint64_t parent_mhz) {
  const struct pbl_clk_pac55xx *scc = prv_scc(ctrl);
  uint32_t div;
  int ret;

  switch (id) {
    case PAC55XX_CLK_PLL:
      ret = prv_pll_set_rate(scc, rate_mhz, parent_mhz);
      if (ret == 0 && scc->state->sclk_on_pll) {
        scc->state->sclk_on_pll = false;
        ret = prv_sclk_switch(ctrl, true);
      }
      return ret;
    case PAC55XX_CLK_HCLK:
    case PAC55XX_CLK_ACLK:
    case PAC55XX_CLK_PCLK:
      if (rate_mhz == 0U || rate_mhz > prv_max_mhz(id) || parent_mhz % rate_mhz != 0U) {
        return -EINVAL;
      }
      div = (uint32_t)(parent_mhz / rate_mhz);
      if (div > DIV_MAX) {
        return -EINVAL;
      }
      prv_set_div(scc, id, div);
      if (id == PAC55XX_CLK_HCLK) {
        prv_update_core_clock(ctrl);
      }
      return 0;
    default:
      return -EINVAL;
  }
}

const struct pbl_clk_controller_ops pbl_clk_pac55xx_ops = {
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
  .set_rate = prv_set_rate,
};

int pbl_clk_pac55xx_init(const struct pbl_device *dev) {
  const struct pbl_clk_pac55xx *scc = PBL_CONTAINER_OF(dev, const struct pbl_clk_pac55xx, ctrl.dev);

  return pbl_clk_assign(scc->assigned);
}

#include PBL_DT_INSTANCES(qorvo_pac55723_scc)
