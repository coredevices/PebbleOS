/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/sf32lb58.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb58_pmuc.h>

// Nominal
#define LRC10_HZ 10000U
#define HRC48_HZ 48000000U

// As the vendor starts the 32 kHz crystal
#define LXT32_BM       2U
#define LXT32_AMP_BM   3U
#define LXT32_READY_US 1000000U

static const struct pbl_clk_sf32lb58_pmuc *prv_pmuc(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_sf32lb58_pmuc, ctrl);
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  switch (id) {
    case SF32LB58_CLK_LRC10:
      *rate_mhz = LRC10_HZ * 1000ULL;
      return 0;
    case SF32LB58_CLK_HRC48:
      *rate_mhz = HRC48_HZ * 1000ULL;
      return 0;
    default:
      *rate_mhz = parent_mhz;
      return parent_mhz != 0U ? 0 : -ENODEV;
  }
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_sf32lb58_pmuc *pmuc = prv_pmuc(ctrl);
  uint32_t cr;

  switch (id) {
    case SF32LB58_CLK_LXT32:
      if (!pbl_clk_is_connected(&pmuc->lxt32)) {
        return -ENOENT;
      }
      *parent = pmuc->lxt32;
      return 0;
    case SF32LB58_CLK_HXT48:
      *parent = pmuc->hxt48;
      return 0;
    case SF32LB58_CLK_HXT48_DLL:
      *parent = (struct pbl_clk)PBL_CLK(ctrl, SF32LB58_CLK_HXT48);
      return 0;
    case SF32LB58_CLK_LP:
      cr = pbl_readl(pmuc->base + SF32LB58_PMUC_CR_OFFSET);
      *parent = (struct pbl_clk)PBL_CLK(
          ctrl, (cr & PMUC_CR_SEL_LPCLK) != 0U ? SF32LB58_CLK_LXT32 : SF32LB58_CLK_LRC10);
      return 0;
    default:
      return -ENOENT;
  }
}

static int prv_lxt32_start(uintptr_t reg) {
  uint32_t cr = pbl_readl(reg);

  // It keeps running through resets
  if ((cr & PMUC_LXT_CR_RDY) != 0U) {
    return 0;
  }

  cr &= ~(PMUC_LXT_CR_EN | PMUC_LXT_CR_RSN);
  pbl_writel(cr, reg);
  cr &= ~(PMUC_LXT_CR_CAP_SEL | PMUC_LXT_CR_BM_MASK | PMUC_LXT_CR_AMP_BM_MASK);
  cr |= PBL_FIELD_PREP(PMUC_LXT_CR_BM_MASK, LXT32_BM) |
        PBL_FIELD_PREP(PMUC_LXT_CR_AMP_BM_MASK, LXT32_AMP_BM) | PMUC_LXT_CR_EN | PMUC_LXT_CR_RSN;
  pbl_writel(cr, reg);

  return PBL_POLL_BUSY_US((pbl_readl(reg) & PMUC_LXT_CR_RDY) != 0U, 1000U, LXT32_READY_US);
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const uintptr_t base = prv_pmuc(ctrl)->base;

  switch (id) {
    case SF32LB58_CLK_HXT48_DLL:
      pbl_modifyl(0U, PMUC_HXT_CR1_BUF_DLL_EN, base + SF32LB58_PMUC_HXT_CR1_OFFSET);
      return 0;
    case SF32LB58_CLK_LXT32:
      return prv_lxt32_start(base + SF32LB58_PMUC_LXT_CR_OFFSET);
    default:
      return 0;
  }
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  if (id == SF32LB58_CLK_HXT48_DLL) {
    pbl_modifyl(PMUC_HXT_CR1_BUF_DLL_EN, 0U, prv_pmuc(ctrl)->base + SF32LB58_PMUC_HXT_CR1_OFFSET);
  }

  return 0;
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  uint32_t sel;

  if (id != SF32LB58_CLK_LP || parent->ctrl != ctrl) {
    return -EINVAL;
  }

  if (parent->id == SF32LB58_CLK_LXT32) {
    sel = PMUC_CR_SEL_LPCLK;
  } else if (parent->id == SF32LB58_CLK_LRC10) {
    sel = 0U;
  } else {
    return -EINVAL;
  }

  pbl_modifyl(PMUC_CR_SEL_LPCLK, sel, prv_pmuc(ctrl)->base + SF32LB58_PMUC_CR_OFFSET);

  return 0;
}

int pbl_clk_sf32lb58_pmuc_init(const struct pbl_device *dev) {
  const struct pbl_clk_sf32lb58_pmuc *pmuc =
      PBL_CONTAINER_OF(dev, const struct pbl_clk_sf32lb58_pmuc, ctrl.dev);
  int ret;

  // The always-on domain runs from it
  ret = pbl_clk_enable(&(struct pbl_clk)PBL_CLK(&pmuc->ctrl, SF32LB58_CLK_LP));
  if (ret != 0) {
    return ret;
  }

  return pbl_clk_assign(pmuc->assigned);
}

const struct pbl_clk_controller_ops pbl_clk_sf32lb58_pmuc_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
};

#include PBL_DT_INSTANCES(sifli_sf32lb58_pmuc_clk)
