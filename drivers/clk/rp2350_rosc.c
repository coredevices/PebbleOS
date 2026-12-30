/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/rp2350_rosc.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_rosc.h>

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_rp2350_rosc *rosc =
      PBL_CONTAINER_OF(ctrl, const struct pbl_clk_rp2350_rosc, ctrl);

  (void)parent_mhz;

  if (id != 0U) {
    return -EINVAL;
  }

  if ((pbl_readl(rosc->base + RP2350_ROSC_STATUS_OFFSET) & ROSC_STATUS_ENABLED) == 0U) {
    *rate_mhz = 0U;
  } else {
    *rate_mhz = (uint64_t)RP2350_ROSC_RESET_HZ * PBL_MILLIHZ_PER_HZ;
  }

  return 0;
}

const struct pbl_clk_controller_ops pbl_clk_rp2350_rosc_ops = {
  .get_rate = prv_get_rate,
};

#include PBL_DT_INSTANCES(raspberrypi_rp2350_rosc)
