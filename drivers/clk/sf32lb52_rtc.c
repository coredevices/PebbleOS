/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/sf32lb.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_rtc.h>

static const struct pbl_clk_sf32lb52_rtc *prv_rtc(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_sf32lb52_rtc, ctrl);
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_sf32lb52_rtc *rtc = prv_rtc(ctrl);

  *parent = (pbl_readl(rtc->base + SF32LB52_RTC_CR_OFFSET) & RTC_CR_LPCKSEL) != 0U ? rtc->lxt32
                                                                                   : rtc->lrc10;

  return 0;
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  const struct pbl_clk_sf32lb52_rtc *rtc = prv_rtc(ctrl);
  uint32_t sel;

  if (pbl_clk_eq(parent, &rtc->lxt32)) {
    sel = RTC_CR_LPCKSEL;
  } else if (pbl_clk_eq(parent, &rtc->lrc10)) {
    sel = 0U;
  } else {
    return -EINVAL;
  }

  pbl_modifyl(RTC_CR_LPCKSEL, sel, rtc->base + SF32LB52_RTC_CR_OFFSET);

  return 0;
}

int pbl_clk_sf32lb52_rtc_init(const struct pbl_device *dev) {
  const struct pbl_clk_sf32lb52_rtc *rtc =
      PBL_CONTAINER_OF(dev, const struct pbl_clk_sf32lb52_rtc, ctrl.dev);
  int ret;

  // The RTC always counts it. Enabled, its new parent starts before it is selected.
  ret = pbl_clk_enable(&(struct pbl_clk)PBL_CLK(&rtc->ctrl, 0));
  if (ret != 0) {
    return ret;
  }

  return pbl_clk_assign(rtc->assigned);
}

const struct pbl_clk_controller_ops pbl_clk_sf32lb52_rtc_ops = {
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_rtc_clk)
