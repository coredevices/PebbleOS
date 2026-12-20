/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/pwm.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

static const struct pbl_clk_pwm *prv_clk(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_pwm, ctrl);
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_pwm *clk = prv_clk(ctrl);
  struct pbl_pwm_state state;

  pbl_pwm_init_state(&clk->pwm, &state);
  state.duty_cycle = (state.period + 1U) / 2U;
  state.enabled = true;

  return pbl_pwm_apply(&clk->pwm, &state);
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  return pbl_pwm_disable(&prv_clk(ctrl)->pwm);
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_pwm *clk = prv_clk(ctrl);

  if (clk->rate_hz != 0U) {
    *rate_mhz = (uint64_t)clk->rate_hz * PBL_MILLIHZ_PER_HZ;
  } else {
    *rate_mhz = (uint64_t)PBL_NSEC_PER_SEC * PBL_MILLIHZ_PER_HZ / clk->pwm.period;
  }

  return 0;
}

int pbl_clk_pwm_init(const struct pbl_device *dev) {
  const struct pbl_clk_pwm *clk = PBL_CONTAINER_OF(dev, const struct pbl_clk_pwm, ctrl.dev);

  if (clk->pwm.period == 0U) {
    return -EINVAL;
  }

  // The period is the one of the rate, rounded to a nanosecond either way
  if (clk->rate_hz != 0U && clk->pwm.period != PBL_NSEC_PER_SEC / clk->rate_hz &&
      clk->pwm.period != PBL_DIV_ROUND_UP(PBL_NSEC_PER_SEC, clk->rate_hz)) {
    return -EINVAL;
  }

  return 0;
}

const struct pbl_clk_controller_ops pbl_clk_pwm_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
};

#include PBL_DT_INSTANCES(pwm_clock)
