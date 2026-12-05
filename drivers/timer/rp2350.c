/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdbool.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/rp2350.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_reg.h>
#include <hardware/rp2350_timer.h>

static inline uint32_t prv_getreg(const struct pbl_timer_rp2350 *timer, uint32_t offset) {
  return pbl_readl(timer->base + offset);
}

static inline void prv_putreg(const struct pbl_timer_rp2350 *timer, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, timer->base + offset);
}

static const struct pbl_timer_rp2350 *prv_ce_timer(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_timer_rp2350_ce, ce)->timer;
}

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  const struct pbl_timer_rp2350 *timer =
      PBL_CONTAINER_OF(cs, const struct pbl_timer_rp2350_cs, cs)->timer;

  return prv_getreg(timer, RP2350_TIMER_TIMERAWL_OFFSET);
}

// Alarms fire only on equality: disarm and force the interrupt if the target already passed
static void prv_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_rp2350 *timer = prv_ce_timer(ce);
  uint32_t target = prv_getreg(timer, RP2350_TIMER_TIMERAWL_OFFSET) + delta;

  prv_putreg(timer, RP2350_TIMER_ARMED_OFFSET, RP2350_TIMER_ALARM0_BIT);
  prv_putreg(timer, RP2350_REG_ALIAS_CLR + RP2350_TIMER_INTF_OFFSET, RP2350_TIMER_ALARM0_BIT);
  prv_putreg(timer, RP2350_TIMER_INTR_OFFSET, RP2350_TIMER_ALARM0_BIT);
  prv_putreg(timer, RP2350_REG_ALIAS_SET + RP2350_TIMER_INTE_OFFSET, RP2350_TIMER_ALARM0_BIT);
  prv_putreg(timer, RP2350_TIMER_ALARM0_OFFSET, target);

  if ((int32_t)(target - prv_getreg(timer, RP2350_TIMER_TIMERAWL_OFFSET)) <= 0) {
    prv_putreg(timer, RP2350_TIMER_ARMED_OFFSET, RP2350_TIMER_ALARM0_BIT);
    if ((prv_getreg(timer, RP2350_TIMER_INTR_OFFSET) & RP2350_TIMER_ALARM0_BIT) == 0U) {
      prv_putreg(timer, RP2350_REG_ALIAS_SET + RP2350_TIMER_INTF_OFFSET, RP2350_TIMER_ALARM0_BIT);
    }
  }
}

static void prv_shutdown(const struct pbl_clockevent *ce) {
  const struct pbl_timer_rp2350 *timer = prv_ce_timer(ce);

  prv_putreg(timer, RP2350_TIMER_ARMED_OFFSET, RP2350_TIMER_ALARM0_BIT);
  prv_putreg(timer, RP2350_REG_ALIAS_CLR + RP2350_TIMER_INTE_OFFSET, RP2350_TIMER_ALARM0_BIT);
  prv_putreg(timer, RP2350_REG_ALIAS_CLR + RP2350_TIMER_INTF_OFFSET, RP2350_TIMER_ALARM0_BIT);
  prv_putreg(timer, RP2350_TIMER_INTR_OFFSET, RP2350_TIMER_ALARM0_BIT);
}

const struct pbl_clocksource_ops pbl_timer_rp2350_cs_ops = {
  .read = prv_read,
};

const struct pbl_clockevent_ops pbl_timer_rp2350_ce_ops = {
  .set_next = prv_set_next,
  .shutdown = prv_shutdown,
};

void pbl_timer_rp2350_isr(const struct pbl_timer_rp2350 *timer) {
  if ((prv_getreg(timer, RP2350_TIMER_INTS_OFFSET) & RP2350_TIMER_ALARM0_BIT) == 0U) {
    return;
  }

  prv_putreg(timer, RP2350_REG_ALIAS_CLR + RP2350_TIMER_INTF_OFFSET, RP2350_TIMER_ALARM0_BIT);
  prv_putreg(timer, RP2350_TIMER_INTR_OFFSET, RP2350_TIMER_ALARM0_BIT);
  // Flush the write so the interrupt does not re-enter on return
  (void)prv_getreg(timer, RP2350_TIMER_INTR_OFFSET);

  pbl_clockevent_handler(timer->ce);
}

static int prv_start(const struct pbl_timer_rp2350 *timer) {
  struct pbl_timer_rp2350_state *state = timer->state;
  int ret;

  if (state->started) {
    return 0;
  }

  ret = pbl_clk_enable(&timer->clk);
  if (ret == 0) {
    ret = pbl_reset_reset(&timer->rst);
  }
  if (ret == 0) {
    ret = pbl_clk_get_rate(&timer->clk, &state->rate_mhz);
  }
  if (ret != 0) {
    return ret;
  }

  prv_shutdown(timer->ce);
  pbl_irq_enable(timer->irq);
  state->started = true;

  return 0;
}

int pbl_timer_rp2350_cs_init(const struct pbl_device *dev) {
  const struct pbl_timer_rp2350 *timer =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_rp2350_cs, cs.dev)->timer;
  int ret;

  ret = prv_start(timer);
  if (ret != 0) {
    return ret;
  }

  pbl_clocksource_set_mhz(timer->cs, timer->state->rate_mhz);

  return 0;
}

int pbl_timer_rp2350_ce_init(const struct pbl_device *dev) {
  const struct pbl_timer_rp2350 *timer =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_rp2350_ce, ce.dev)->timer;
  int ret;

  ret = prv_start(timer);
  if (ret != 0) {
    return ret;
  }

  pbl_clockevent_set_hz(timer->ce, (uint32_t)(timer->state->rate_mhz / PBL_MILLIHZ_PER_HZ));

  return 0;
}

#include PBL_DT_INSTANCES(raspberrypi_rp2350_timer)
