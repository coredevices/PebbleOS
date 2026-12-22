/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/pwm/sf32lb_gptim.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/sifli/idle.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/sf32lb52_gptim.h>

#define SEQ_MARGIN_MS 10U

static const struct pbl_pwm_sf32lb_gptim *prv_gptim(const struct pbl_pwm_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_pwm_sf32lb_gptim, ctrl);
}

static inline uint32_t prv_getreg(const struct pbl_pwm_sf32lb_gptim *gptim, uint32_t offset) {
  return pbl_readl(gptim->base + offset);
}

static inline void prv_putreg(const struct pbl_pwm_sf32lb_gptim *gptim, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, gptim->base + offset);
}

static void prv_set_mode(const struct pbl_pwm_sf32lb_gptim *gptim, uint8_t ch, uint32_t ocm) {
  pbl_modifyl(GPTIM_CCMR_CCS_MASK(ch) | GPTIM_CCMR_OCM_MASK(ch) | GPTIM_CCMR_OCPE(ch),
              PBL_FIELD_PREP(GPTIM_CCMR_OCM_MASK(ch), ocm) | GPTIM_CCMR_OCPE(ch),
              gptim->base + SF32LB52_GPTIM_CCMR_OFFSET(ch));
}

struct prv_timing {
  // Counter clock in kHz
  uint64_t khz;
  uint32_t psc;
  uint32_t arr;
};

static int prv_get_timing(const struct pbl_pwm_sf32lb_gptim *gptim, uint32_t period,
                          struct prv_timing *t) {
  uint64_t cycles;
  uint64_t freq;
  int ret;

  ret = pbl_clk_get_rate(&gptim->clk, &freq);
  if (ret != 0) {
    return ret;
  }
  t->khz = freq / 1000U;

  cycles = ((uint64_t)period * t->khz) / PBL_NSEC_PER_SEC;
  t->psc = PBL_MAX((uint32_t)PBL_DIV_ROUND_UP(cycles, GPTIM_ARR_MASK), 1U);
  if (t->psc > GPTIM_PSC_MASK + 1U) {
    return -EINVAL;
  }

  t->arr = (uint32_t)(cycles / t->psc);
  if (t->arr < 2U) {
    return -EINVAL;
  }

  return 0;
}

static uint32_t prv_get_ccr(const struct prv_timing *t, uint32_t duty_cycle) {
  return (uint32_t)PBL_MIN((((uint64_t)duty_cycle * t->khz) / PBL_NSEC_PER_SEC) / t->psc, t->arr);
}

static uint32_t prv_get_ccp(uint8_t channel, enum pbl_pwm_polarity polarity) {
  return (polarity == PBL_PWM_POLARITY_INVERSED) ? GPTIM_CCER_CCP(channel) : 0U;
}

static void prv_stop(const struct pbl_pwm_sf32lb_gptim *gptim, uint8_t channel, uint32_t ccp) {
  struct pbl_pwm_sf32lb_gptim_state *st = gptim->state;
  uint8_t others;

  pbl_irq_lock();

  others = st->running & ~PBL_BIT(channel);

  prv_set_mode(gptim, channel, GPTIM_CCMR_OCM_FORCE_LOW);
  pbl_modifyl(GPTIM_CCER_CCP(channel), ccp, gptim->base + SF32LB52_GPTIM_CCER_OFFSET);
  pbl_modifyl(0U, GPTIM_CCER_CCE(channel), gptim->base + SF32LB52_GPTIM_CCER_OFFSET);
  if (others == 0U && st->running != 0U) {
    prv_putreg(gptim, SF32LB52_GPTIM_CR1_OFFSET, 0U);
    pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPSLEEP);
  }
  st->running = others;

  pbl_irq_unlock();
}

static int prv_start(const struct pbl_pwm_sf32lb_gptim *gptim, uint8_t channel,
                     const struct prv_timing *t, uint32_t ccp, uint32_t ccr) {
  struct pbl_pwm_sf32lb_gptim_state *st = gptim->state;
  bool new_timing;
  uint8_t others;

  pbl_irq_lock();

  others = st->running & ~PBL_BIT(channel);
  new_timing = t->psc != st->psc || t->arr != st->arr;

  if (others != 0U && new_timing) {
    pbl_irq_unlock();
    return -EBUSY;
  }

  pbl_modifyl(GPTIM_CCER_CCP(channel), ccp, gptim->base + SF32LB52_GPTIM_CCER_OFFSET);
  prv_putreg(gptim, SF32LB52_GPTIM_CCR_OFFSET(channel), ccr);
  prv_set_mode(gptim, channel, GPTIM_CCMR_OCM_PWM1);
  pbl_modifyl(0U, GPTIM_CCER_CCE(channel), gptim->base + SF32LB52_GPTIM_CCER_OFFSET);

  // A new period restarts the count, a new duty cycle waits for the end of the period
  if (st->running == 0U || new_timing) {
    prv_putreg(gptim, SF32LB52_GPTIM_CR1_OFFSET, GPTIM_CR1_ARPE);
    prv_putreg(gptim, SF32LB52_GPTIM_PSC_OFFSET, t->psc - 1U);
    prv_putreg(gptim, SF32LB52_GPTIM_ARR_OFFSET, t->arr - 1U);
    prv_putreg(gptim, SF32LB52_GPTIM_EGR_OFFSET, GPTIM_EGR_UG);
    prv_putreg(gptim, SF32LB52_GPTIM_CR1_OFFSET, GPTIM_CR1_ARPE | GPTIM_CR1_CEN);
  }

  // PCLK stops in deep sleep, which would freeze the outputs
  if (st->running == 0U) {
    pbl_idle_state_block(SOC_SF32LB_IDLE_DEEPSLEEP);
  }

  st->running = others | PBL_BIT(channel);
  st->psc = t->psc;
  st->arr = t->arr;

  pbl_irq_unlock();

  return 0;
}

static int prv_apply(const struct pbl_pwm_controller *ctrl, uint8_t channel,
                     const struct pbl_pwm_state *state) {
  const struct pbl_pwm_sf32lb_gptim *gptim = prv_gptim(ctrl);
  uint32_t ccp;
  struct prv_timing t;
  int ret;

  if (channel >= GPTIM_NUM_CHANNELS) {
    return -EINVAL;
  }

  ccp = prv_get_ccp(channel, state->polarity);

  if (!state->enabled) {
    prv_stop(gptim, channel, ccp);
    return 0;
  }

  ret = prv_get_timing(gptim, state->period, &t);
  if (ret != 0) {
    return ret;
  }

  return prv_start(gptim, channel, &t, ccp, prv_get_ccr(&t, state->duty_cycle));
}

#ifdef CONFIG_PWM_SEQUENCE
static void prv_seq_done(void *arg, int status) {
  const struct pbl_pwm_sf32lb_gptim *gptim = arg;

  gptim->state->seq_ret = status;
  pbl_sem_give(&gptim->state->seq_done);
}

static int prv_run_sequence(const struct pbl_pwm_sf32lb_gptim *gptim, uint8_t channel,
                            const struct prv_timing *t, uint32_t ccp,
                            const struct pbl_pwm_state *state, uint32_t *ccrs, size_t num) {
  const struct pbl_dma_slave_config cfg = {
    .dst_addr = gptim->base + SF32LB52_GPTIM_CCR_OFFSET(channel),
    .dst_addr_width = PBL_DMA_SLAVE_BUSWIDTH_4_BYTES,
  };
  uint32_t ms = (uint32_t)(((uint64_t)state->period * num) / PBL_NSEC_PER_MSEC) + SEQ_MARGIN_MS;
  int ret;

  ret = pbl_dma_slave_config(gptim->dma, &cfg);
  if (ret != 0) {
    return ret;
  }

  // Low periods until the first update that requests a transfer
  ret = prv_start(gptim, channel, t, ccp, 0U);
  if (ret != 0) {
    return ret;
  }

  pbl_dcache_flush_range(ccrs, num * sizeof(ccrs[0]));
  pbl_sem_reset(&gptim->state->seq_done);
  ret = pbl_dma_prep_slave_single(gptim->dma, ccrs, num * sizeof(ccrs[0]), PBL_DMA_MEM_TO_DEV,
                                  prv_seq_done, (void *)gptim);
  if (ret != 0) {
    prv_stop(gptim, channel, ccp);
    return ret;
  }

  prv_putreg(gptim, SF32LB52_GPTIM_DIER_OFFSET, GPTIM_DIER_UDE);
  ret = pbl_sem_take(&gptim->state->seq_done, PBL_MSEC(ms));
  if (ret == 0) {
    ret = gptim->state->seq_ret;
    // The value written last, low, starts with the next period
    pbl_busy_wait_us(PBL_DIV_ROUND_UP(state->period, (uint32_t)PBL_NSEC_PER_USEC));
  }
  prv_putreg(gptim, SF32LB52_GPTIM_DIER_OFFSET, 0U);

  if (ret != 0) {
    (void)pbl_dma_terminate(gptim->dma);
  }
  prv_stop(gptim, channel, ccp);

  return ret;
}

static int prv_play_sequence(const struct pbl_pwm_controller *ctrl, uint8_t channel,
                             const struct pbl_pwm_state *state, uint32_t *duty_cycles, size_t num) {
  const struct pbl_pwm_sf32lb_gptim *gptim = prv_gptim(ctrl);
  struct prv_timing t;
  int ret;

  if (gptim->dma == nullptr) {
    return -ENOTSUP;
  }

  ret = prv_get_timing(gptim, state->period, &t);
  if (ret != 0) {
    return ret;
  }

  for (size_t i = 0U; i < num; i++) {
    duty_cycles[i] = prv_get_ccr(&t, duty_cycles[i]);
  }

  pbl_mutex_lock(&gptim->state->seq_lock, PBL_FOREVER);
  ret = prv_run_sequence(gptim, channel, &t, prv_get_ccp(channel, state->polarity), state,
                         duty_cycles, num);
  pbl_mutex_unlock(&gptim->state->seq_lock);

  return ret;
}
#endif

int pbl_pwm_sf32lb_gptim_init(const struct pbl_device *dev) {
  const struct pbl_pwm_sf32lb_gptim *gptim =
      PBL_CONTAINER_OF(dev, const struct pbl_pwm_sf32lb_gptim, ctrl.dev);
  int ret;

  ret = pbl_clk_enable(&gptim->clk);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(gptim, SF32LB52_GPTIM_CR1_OFFSET, 0U);
  prv_putreg(gptim, SF32LB52_GPTIM_CCER_OFFSET, 0U);

  // Outputs start at their inactive level
  for (uint8_t ch = 0U; ch < GPTIM_NUM_CHANNELS; ch++) {
    prv_set_mode(gptim, ch, GPTIM_CCMR_OCM_FORCE_LOW);
  }

  return pbl_pinctrl_select_state(&gptim->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
}

const struct pbl_pwm_controller_ops pbl_pwm_sf32lb_gptim_ops = {
  .apply = prv_apply,
#ifdef CONFIG_PWM_SEQUENCE
  .play_sequence = prv_play_sequence,
#endif
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_gptim_pwm)
