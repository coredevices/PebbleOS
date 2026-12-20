/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/da1453x.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/da1453x_timer.h>

// The on-counter divides the Timer0 clock by 10
#define TIMER0_PRESCALE 10U

static int prv_clk_on(const struct pbl_clk *clk, uint64_t *rate_mhz) {
  int ret;

  ret = pbl_clk_init(clk);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_clk_enable(clk);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_clk_get_rate(clk, rate_mhz);
  if (ret != 0) {
    return ret;
  }

  return *rate_mhz != 0U ? 0 : -EINVAL;
}

static const struct pbl_timer_da1453x_timer0 *prv_timer0(const struct pbl_clockevent *ce) {
  return PBL_CONTAINER_OF(ce, const struct pbl_timer_da1453x_timer0, ce);
}

static void prv_timer0_stop(const struct pbl_timer_da1453x_timer0 *timer) {
  pbl_writew(TIMER0_CTRL_TIM0_CLK_SEL, timer->base + DA1453X_TIMER0_CTRL_OFFSET);
  pbl_irq_clear_pending(timer->irq);
}

// The interrupt the timer raises as it starts is not the event
static void prv_timer0_set_next(const struct pbl_clockevent *ce, uint32_t delta) {
  const struct pbl_timer_da1453x_timer0 *timer = prv_timer0(ce);

  prv_timer0_stop(timer);
  pbl_writew((uint16_t)delta, timer->base + DA1453X_TIMER0_ON_OFFSET);
  timer->state->starting = true;
  pbl_writew(TIMER0_CTRL_TIM0_CLK_SEL | TIMER0_CTRL_TIM0_CLK_DIV | TIMER0_CTRL_TIM0_CTRL,
             timer->base + DA1453X_TIMER0_CTRL_OFFSET);
}

static void prv_timer0_shutdown(const struct pbl_clockevent *ce) {
  prv_timer0_stop(prv_timer0(ce));
}

const struct pbl_clockevent_ops pbl_timer_da1453x_timer0_ops = {
  .set_next = prv_timer0_set_next,
  .shutdown = prv_timer0_shutdown,
};

void pbl_timer_da1453x_timer0_isr(const struct pbl_timer_da1453x_timer0 *timer) {
  if (timer->state->starting) {
    timer->state->starting = false;
    return;
  }

  // It runs again otherwise: one shot only
  prv_timer0_stop(timer);
  pbl_clockevent_handler(&timer->ce);
}

int pbl_timer_da1453x_timer0_init(const struct pbl_device *dev) {
  const struct pbl_timer_da1453x_timer0 *timer =
      prv_timer0(PBL_CONTAINER_OF(dev, const struct pbl_clockevent, dev));
  uint64_t rate_mhz;
  int ret;

  ret = prv_clk_on(&timer->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  prv_timer0_stop(timer);
  pbl_writew(0U, timer->base + DA1453X_TIMER0_RELOAD_M_OFFSET);
  pbl_writew(0U, timer->base + DA1453X_TIMER0_RELOAD_N_OFFSET);
  pbl_clockevent_set_hz(&timer->ce, (uint32_t)(rate_mhz / 1000U / TIMER0_PRESCALE));
  pbl_irq_enable(timer->irq);

  return 0;
}

static const struct pbl_timer_da1453x_timer1 *prv_timer1(const struct pbl_clocksource *cs) {
  return PBL_CONTAINER_OF(cs, const struct pbl_timer_da1453x_timer1, cs);
}

// The counter runs on another clock: two equal reads in a row
static uint32_t prv_timer1_read(const struct pbl_clocksource *cs) {
  const uintptr_t status = prv_timer1(cs)->base + DA1453X_TIMER1_STATUS_OFFSET;
  uint32_t prev;
  uint32_t val = pbl_readl(status) & TIMER1_STATUS_VALUE_MASK;

  do {
    prev = val;
    val = pbl_readl(status) & TIMER1_STATUS_VALUE_MASK;
  } while (val != prev);

  return val;
}

const struct pbl_clocksource_ops pbl_timer_da1453x_timer1_ops = {
  .read = prv_timer1_read,
};

int pbl_timer_da1453x_timer1_init(const struct pbl_device *dev) {
  const struct pbl_timer_da1453x_timer1 *timer =
      prv_timer1(PBL_CONTAINER_OF(dev, const struct pbl_clocksource, dev));
  uint64_t rate_mhz;
  int ret;

  ret = prv_clk_on(&timer->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  pbl_writel(TIMER1_CTRL_CLK_EN | TIMER1_CTRL_FREE_RUN | TIMER1_CTRL_RELOAD_MASK,
             timer->base + DA1453X_TIMER1_CTRL_OFFSET);
  pbl_modifyl(0U, TIMER1_CTRL_ENABLE, timer->base + DA1453X_TIMER1_CTRL_OFFSET);
  pbl_clocksource_set_mhz(&timer->cs, rate_mhz);

  return 0;
}

#include PBL_DT_INSTANCES(renesas_da14535_timer0)
#include PBL_DT_INSTANCES(renesas_da14535_timer1)
