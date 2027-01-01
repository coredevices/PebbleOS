/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/nrf52.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/nrf52_clock.h>

#define HFCLK_RATE_MHZ 64000000000ULL

#define HFCLKSTAT_XTAL_RUNNING (CLOCK_HFCLKSTAT_SRC_XTAL | CLOCK_HFCLKSTAT_STATE)
#define LFCLKSTAT_MASK         (CLOCK_LFCLKSTAT_SRC_MASK | CLOCK_LFCLKSTAT_STATE)
#define LFCLKSTAT_XTAL_RUNNING (CLOCK_LFCLKSTAT_SRC_XTAL | CLOCK_LFCLKSTAT_STATE)

// What runs on HFXO is served within this long of its interrupts. The radio replies 150 us after
// a reception, most of which its handler needs, so nothing is left for an idle hook to undo.
#define HFXO_WAKE_LATENCY_US 10U

// How many times to read the status while LFCLK stops, some milliseconds in all. There is no system
// clock yet to measure a timeout with.
#define LFCLK_STOP_READS 50000U

static struct pbl_idle_latency_request s_hfxo_latency;

static const struct pbl_clk_nrf52 *prv_clock(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_nrf52, ctrl);
}

static inline uint32_t prv_getreg(const struct pbl_clk_nrf52 *clock, uint32_t offset) {
  return pbl_readl(clock->base + offset);
}

static inline void prv_putreg(const struct pbl_clk_nrf52 *clock, uint32_t offset, uint32_t value) {
  pbl_writel(value, clock->base + offset);
}

static void prv_start(const struct pbl_clk_nrf52 *clock, uint32_t task, uint32_t event) {
  prv_putreg(clock, event, 0U);
  prv_putreg(clock, task, 1U);
  // TODO: time out and fall back to the calibrated RC for LFCLK, which needs a runtime BLE SCA.
  // Until then, the bootloader's watchdog reboots if a crystal does not start.
  while (prv_getreg(clock, event) == 0U) {
  }
  prv_putreg(clock, event, 0U);
}

static bool prv_lfclk_is_running(const struct pbl_clk_nrf52 *clock) {
  return (prv_getreg(clock, NRF52_CLOCK_LFCLKSTAT_OFFSET) & CLOCK_LFCLKSTAT_STATE) != 0U;
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_nrf52 *clock = prv_clock(ctrl);

  switch (id) {
    case NRF52_CLK_HFCLK:
      prv_putreg(clock, NRF52_CLOCK_TASKS_HFCLKSTOP_OFFSET, 1U);
      pbl_idle_latency_request_remove(&s_hfxo_latency);
      return 0;
    case NRF52_CLK_LFCLK:
      prv_putreg(clock, NRF52_CLOCK_TASKS_LFCLKSTOP_OFFSET, 1U);
      return 0;
    default:
      return -EINVAL;
  }
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const struct pbl_clk_nrf52 *clock = prv_clock(ctrl);

  switch (id) {
    case NRF52_CLK_HFCLK:
      pbl_idle_latency_request_add(&s_hfxo_latency, HFXO_WAKE_LATENCY_US);
      if ((prv_getreg(clock, NRF52_CLOCK_HFCLKSTAT_OFFSET) & HFCLKSTAT_XTAL_RUNNING) !=
          HFCLKSTAT_XTAL_RUNNING) {
        prv_start(clock, NRF52_CLOCK_TASKS_HFCLKSTART_OFFSET,
                  NRF52_CLOCK_EVENTS_HFCLKSTARTED_OFFSET);
      }
      return 0;
    case NRF52_CLK_LFCLK:
      if ((prv_getreg(clock, NRF52_CLOCK_LFCLKSTAT_OFFSET) & LFCLKSTAT_MASK) !=
          LFCLKSTAT_XTAL_RUNNING) {
        if (prv_lfclk_is_running(clock)) {
          (void)prv_disable(ctrl, id);
          for (uint32_t i = 0U; i < LFCLK_STOP_READS && prv_lfclk_is_running(clock); i++)
            ;
        }

        prv_putreg(clock, NRF52_CLOCK_LFCLKSRC_OFFSET, CLOCK_LFCLKSRC_SRC_XTAL);
        prv_start(clock, NRF52_CLOCK_TASKS_LFCLKSTART_OFFSET,
                  NRF52_CLOCK_EVENTS_LFCLKSTARTED_OFFSET);
      }
      return 0;
    default:
      return -EINVAL;
  }
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  switch (id) {
    case NRF52_CLK_HFCLK:
      *rate_mhz = HFCLK_RATE_MHZ;
      return 0;
    case NRF52_CLK_LFCLK:
      *rate_mhz = parent_mhz;
      return 0;
    default:
      return -EINVAL;
  }
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  const struct pbl_clk_nrf52 *clock = prv_clock(ctrl);

  switch (id) {
    case NRF52_CLK_HFCLK:
      *parent = clock->hfxo;
      return 0;
    case NRF52_CLK_LFCLK:
      *parent = clock->lfxo;
      return 0;
    default:
      return -EINVAL;
  }
}

const struct pbl_clk_controller_ops pbl_clk_nrf52_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
};

#include PBL_DT_INSTANCES(nordic_nrf52832_clock_clk)
