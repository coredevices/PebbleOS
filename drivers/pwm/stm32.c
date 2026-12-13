/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/pwm/stm32.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/soc/st/idle.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/stm32_tim.h>

static const struct pbl_pwm_stm32 *prv_tim(const struct pbl_pwm_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_pwm_stm32, ctrl);
}

static inline uint32_t prv_getreg(const struct pbl_pwm_stm32 *tim, uint32_t offset) {
  return pbl_readl(tim->base + offset);
}

static inline void prv_putreg(const struct pbl_pwm_stm32 *tim, uint32_t offset, uint32_t value) {
  pbl_writel(value, tim->base + offset);
}

static void prv_set_mode(const struct pbl_pwm_stm32 *tim, uint8_t ch, uint32_t ocm) {
  pbl_modifyl(TIM_CCMR_CCS_MASK(ch) | TIM_CCMR_OCM_MASK(ch) | TIM_CCMR_OCPE(ch),
              PBL_FIELD_PREP(TIM_CCMR_OCM_MASK(ch), ocm) | TIM_CCMR_OCPE(ch),
              tim->base + STM32_TIM_CCMR_OFFSET(ch));
}

static int prv_apply(const struct pbl_pwm_controller *ctrl, uint8_t channel,
                     const struct pbl_pwm_state *state) {
  const struct pbl_pwm_stm32 *tim = prv_tim(ctrl);
  struct pbl_pwm_stm32_state *st = tim->state;
  uint32_t ccp = (state->polarity == PBL_PWM_POLARITY_INVERSED) ? TIM_CCER_CCP(channel) : 0U;
  uint64_t cycles;
  uint64_t freq;
  uint32_t psc = 0U;
  uint32_t arr = 0U;
  uint32_t ccr = 0U;
  uint8_t others;
  int ret;

  if (channel >= TIM_NUM_CHANNELS) {
    return -EINVAL;
  }

  if (state->enabled) {
    ret = pbl_clk_get_rate(&tim->clk, &freq);
    if (ret != 0) {
      return ret;
    }
    freq /= PBL_MILLIHZ_PER_HZ;

    cycles = ((uint64_t)state->period * freq) / PBL_NSEC_PER_SEC;
    psc = (uint32_t)PBL_DIV_ROUND_UP(cycles, (uint64_t)st->arr_max + 1U);
    if (psc == 0U) {
      psc = 1U;
    }
    if (psc > TIM_PSC_MASK + 1U) {
      return -EINVAL;
    }

    arr = (uint32_t)(cycles / psc);
    if (arr < 2U) {
      return -EINVAL;
    }

    ccr = (uint32_t)PBL_MIN((((uint64_t)state->duty_cycle * freq) / PBL_NSEC_PER_SEC) / psc, arr);
  }

  pbl_irq_lock();

  others = st->running & ~PBL_BIT(channel);

  if (!state->enabled) {
    prv_set_mode(tim, channel, TIM_CCMR_OCM_FORCE_LOW);
    pbl_modifyl(TIM_CCER_CCP(channel), ccp | TIM_CCER_CCE(channel),
                tim->base + STM32_TIM_CCER_OFFSET);
    if (others == 0U && st->running != 0U) {
      prv_putreg(tim, STM32_TIM_CR1_OFFSET, 0U);
      pbl_idle_state_release(SOC_STM32_IDLE_STOP);
    }
    st->running = others;
    pbl_irq_unlock();
    return 0;
  }

  if (others != 0U && (psc != st->psc || arr != st->arr)) {
    pbl_irq_unlock();
    return -EBUSY;
  }

  pbl_modifyl(TIM_CCER_CCP(channel), ccp, tim->base + STM32_TIM_CCER_OFFSET);
  prv_putreg(tim, STM32_TIM_CCR_OFFSET(channel), ccr);
  prv_set_mode(tim, channel, TIM_CCMR_OCM_PWM1);
  pbl_modifyl(0U, TIM_CCER_CCE(channel), tim->base + STM32_TIM_CCER_OFFSET);

  // A new period restarts the count, a new duty cycle waits for the end of the period
  if (st->running == 0U || psc != st->psc || arr != st->arr) {
    prv_putreg(tim, STM32_TIM_CR1_OFFSET, TIM_CR1_ARPE);
    prv_putreg(tim, STM32_TIM_PSC_OFFSET, psc - 1U);
    prv_putreg(tim, STM32_TIM_ARR_OFFSET, arr - 1U);
    prv_putreg(tim, STM32_TIM_EGR_OFFSET, TIM_EGR_UG);
    prv_putreg(tim, STM32_TIM_CR1_OFFSET, TIM_CR1_ARPE | TIM_CR1_CEN);
  }

  // The timer clock stops in Stop, which would freeze the outputs
  if (st->running == 0U) {
    pbl_idle_state_block(SOC_STM32_IDLE_STOP);
  }

  st->running = others | PBL_BIT(channel);
  st->psc = psc;
  st->arr = arr;

  pbl_irq_unlock();

  return 0;
}

int pbl_pwm_stm32_init(const struct pbl_device *dev) {
  const struct pbl_pwm_stm32 *tim = PBL_CONTAINER_OF(dev, const struct pbl_pwm_stm32, ctrl.dev);
  int ret;

  ret = pbl_clk_enable(&tim->clk);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(tim, STM32_TIM_CR1_OFFSET, 0U);

  // The counter is 16 or 32 bits wide, as the reload register keeps
  prv_putreg(tim, STM32_TIM_ARR_OFFSET, UINT32_MAX);
  tim->state->arr_max = prv_getreg(tim, STM32_TIM_ARR_OFFSET);

  // Advanced timers, which have complementary outputs, gate every output with MOE
  prv_putreg(tim, STM32_TIM_CCER_OFFSET, TIM_CCER_CCNE(0));
  if ((prv_getreg(tim, STM32_TIM_CCER_OFFSET) & TIM_CCER_CCNE(0)) != 0U) {
    pbl_modifyl(0U, TIM_BDTR_MOE, tim->base + STM32_TIM_BDTR_OFFSET);
  }
  prv_putreg(tim, STM32_TIM_CCER_OFFSET, 0U);

  // Outputs start at their inactive level
  for (uint8_t ch = 0U; ch < TIM_NUM_CHANNELS; ch++) {
    prv_set_mode(tim, ch, TIM_CCMR_OCM_FORCE_LOW);
  }

  return pbl_pinctrl_select_state(&tim->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
}

const struct pbl_pwm_controller_ops pbl_pwm_stm32_ops = {
  .apply = prv_apply,
};

#include PBL_DT_INSTANCES(st_stm32_pwm)
