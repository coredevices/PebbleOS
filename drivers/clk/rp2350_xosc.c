/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/rp2350_xosc.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_xosc.h>

#define XOSC_TIMEOUT_US 100000U

static const struct pbl_clk_rp2350_xosc *prv_xosc(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_rp2350_xosc, ctrl);
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  if (id != 0U) {
    return -EINVAL;
  }

  *parent = prv_xosc(ctrl)->parent;

  return 0;
}

const struct pbl_clk_controller_ops pbl_clk_rp2350_xosc_ops = {
  .get_parent = prv_get_parent,
};

int pbl_clk_rp2350_xosc_init(const struct pbl_device *dev) {
  const struct pbl_clk_rp2350_xosc *xosc =
      PBL_CONTAINER_OF(dev, const struct pbl_clk_rp2350_xosc, ctrl.dev);
  uint64_t rate_mhz;
  uint64_t rate_hz;
  uint64_t startup_delay;
  uint32_t range;
  int ret;

  if ((pbl_readl(xosc->base + RP2350_XOSC_STATUS_OFFSET) & XOSC_STATUS_STABLE) != 0U) {
    return 0;
  }

  ret = pbl_clk_get_rate(&xosc->parent, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  rate_hz = rate_mhz / PBL_MILLIHZ_PER_HZ;
  if (rate_hz == 0U) {
    return -EINVAL;
  }

  if (rate_mhz <= PBL_MHZ_TO_MILLIHZ(15)) {
    range = XOSC_CTRL_FREQ_RANGE_1_15MHZ;
  } else if (rate_mhz <= PBL_MHZ_TO_MILLIHZ(30)) {
    range = XOSC_CTRL_FREQ_RANGE_10_30MHZ;
  } else if (rate_mhz <= PBL_MHZ_TO_MILLIHZ(60)) {
    range = XOSC_CTRL_FREQ_RANGE_25_60MHZ;
  } else {
    range = XOSC_CTRL_FREQ_RANGE_40_100MHZ;
  }

  // (~4 ms * f_xtal) / 256 per RP2350 datasheet
  startup_delay = PBL_MIN(PBL_MAX(PBL_DIV_ROUND_UP(rate_hz / 1000U, 256ULL) * 4ULL, 1ULL),
                          (uint64_t)XOSC_STARTUP_DELAY_MASK);

  pbl_writel(PBL_FIELD_PREP(XOSC_STARTUP_DELAY_MASK, startup_delay),
             xosc->base + RP2350_XOSC_STARTUP_OFFSET);
  pbl_writel(PBL_FIELD_PREP(XOSC_CTRL_FREQ_RANGE_MASK, range) |
                 PBL_FIELD_PREP(XOSC_CTRL_ENABLE_MASK, XOSC_CTRL_ENABLE_ON),
             xosc->base + RP2350_XOSC_CTRL_OFFSET);

  return PBL_POLL_BUSY_US(
      (pbl_readl(xosc->base + RP2350_XOSC_STATUS_OFFSET) & XOSC_STATUS_STABLE) != 0U, 10U,
      XOSC_TIMEOUT_US);
}

#include PBL_DT_INSTANCES(raspberrypi_rp2350_xosc)
