/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/rp2350_ticks.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_ticks.h>

PBL_LOG_MODULE_DECLARE(driver_clk, CONFIG_DRIVER_CLK_LOG_LEVEL);

#define TICK_RATE_MHZ    PBL_MHZ_TO_MILLIHZ(1)
#define TICKS_STRIDE     0x0cU
#define TICKS_TIMEOUT_US 10000U

static const struct pbl_clk_rp2350_ticks *prv_ticks(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_rp2350_ticks, ctrl);
}

static uintptr_t prv_tick_base(const struct pbl_clk_rp2350_ticks *ticks, uint32_t id) {
  return ticks->base + (id * TICKS_STRIDE);
}

static int prv_calc_cycles(uint64_t ref_mhz, uint32_t *cycles_out) {
  uint64_t cycles;

  if (ref_mhz == 0U || (ref_mhz % TICK_RATE_MHZ) != 0U) {
    return -EINVAL;
  }

  cycles = ref_mhz / TICK_RATE_MHZ;
  if (cycles == 0U || cycles > TICKS_CYCLES_MASK) {
    return -EINVAL;
  }

  *cycles_out = (uint32_t)cycles;

  return 0;
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_rp2350_ticks *ticks = prv_ticks(ctrl);
  uintptr_t tick;
  uint64_t ref_mhz;
  uint32_t cycles;
  int ret;

  if (id >= PBL_CLK_RP2350_TICKS_NUM_CLKS) {
    return -EINVAL;
  }

  ret = pbl_clk_get_rate(&ticks->ref, &ref_mhz);
  if (ret != 0) {
    return ret;
  }

  ret = prv_calc_cycles(ref_mhz, &cycles);
  if (ret != 0) {
    return ret;
  }

  tick = prv_tick_base(ticks, id);
  pbl_writel(0U, tick + RP2350_TICKS_CTRL_OFFSET);
  pbl_writel(cycles, tick + RP2350_TICKS_CYCLES_OFFSET);
  pbl_writel(TICKS_CTRL_ENABLE, tick + RP2350_TICKS_CTRL_OFFSET);

  return PBL_POLL_BUSY_US((pbl_readl(tick + RP2350_TICKS_CTRL_OFFSET) & TICKS_CTRL_RUNNING) != 0U,
                          1U, TICKS_TIMEOUT_US);
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_rp2350_ticks *ticks = prv_ticks(ctrl);

  if (id >= PBL_CLK_RP2350_TICKS_NUM_CLKS) {
    return -EINVAL;
  }

  pbl_writel(0U, prv_tick_base(ticks, id) + RP2350_TICKS_CTRL_OFFSET);

  return 0;
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  if (id >= PBL_CLK_RP2350_TICKS_NUM_CLKS) {
    return -EINVAL;
  }

  *parent = prv_ticks(ctrl)->ref;

  return 0;
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  const struct pbl_clk_rp2350_ticks *ticks = prv_ticks(ctrl);
  uintptr_t tick;
  uint32_t cycles;

  if (id >= PBL_CLK_RP2350_TICKS_NUM_CLKS) {
    return -EINVAL;
  }

  tick = prv_tick_base(ticks, id);
  if ((pbl_readl(tick + RP2350_TICKS_CTRL_OFFSET) & TICKS_CTRL_RUNNING) == 0U) {
    *rate_mhz = 0U;
    return 0;
  }

  cycles = PBL_FIELD_GET(TICKS_CYCLES_MASK, pbl_readl(tick + RP2350_TICKS_CYCLES_OFFSET));
  if (cycles == 0U) {
    cycles = 512U;
  }
  *rate_mhz = parent_mhz / cycles;

  return 0;
}

static void prv_ref_rate_changed(struct pbl_clk_notifier *nb, uint64_t rate_mhz) {
  struct pbl_clk_rp2350_ticks_state *state =
      PBL_CONTAINER_OF(nb, struct pbl_clk_rp2350_ticks_state, ref_nb);
  const struct pbl_clk_rp2350_ticks *ticks = state->ticks;
  uint32_t cycles;

  if (prv_calc_cycles(rate_mhz, &cycles) != 0) {
    PBL_LOG_ERR("Cannot derive 1 MHz tick from clk_ref rate %" PRIu64 " mHz", rate_mhz);
    return;
  }

  for (uint32_t id = 0U; id < PBL_CLK_RP2350_TICKS_NUM_CLKS; id++) {
    uintptr_t tick = prv_tick_base(ticks, id);

    if ((pbl_readl(tick + RP2350_TICKS_CTRL_OFFSET) & TICKS_CTRL_RUNNING) != 0U) {
      pbl_writel(cycles, tick + RP2350_TICKS_CYCLES_OFFSET);
    }
  }
}

const struct pbl_clk_controller_ops pbl_clk_rp2350_ticks_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_parent = prv_get_parent,
  .get_rate = prv_get_rate,
};

int pbl_clk_rp2350_ticks_init(const struct pbl_device *dev) {
  const struct pbl_clk_rp2350_ticks *ticks =
      PBL_CONTAINER_OF(dev, const struct pbl_clk_rp2350_ticks, ctrl.dev);
  struct pbl_clk_rp2350_ticks_state *state = ticks->state;

  state->ticks = ticks;
  state->ref_nb.clk = ticks->ref;
  state->ref_nb.fn = prv_ref_rate_changed;
  pbl_clk_notifier_register(&state->ref_nb);

  return 0;
}

#include PBL_DT_INSTANCES(raspberrypi_rp2350_ticks)
