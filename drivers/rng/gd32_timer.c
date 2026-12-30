/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/crypto/sha256.h>
#include <pbl/devicetree.h>
#include <pbl/drivers/rng/gd32_timer.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/types.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/gd32_gpio.h>

PBL_LOG_MODULE_DEFINE(driver_rng_gd32_timer, CONFIG_DRIVER_RNG_LOG_LEVEL);

#define TIMER_CTL0_OFFSET     0x00U
#define TIMER_DMAINTEN_OFFSET 0x0cU
#define TIMER_INTF_OFFSET     0x10U
#define TIMER_SWEVG_OFFSET    0x14U
#define TIMER_CHCTL1_OFFSET   0x1cU
#define TIMER_CHCTL2_OFFSET   0x20U
#define TIMER_PSC_OFFSET      0x28U
#define TIMER_CAR_OFFSET      0x2cU
#define TIMER_CH3CV_OFFSET    0x40U

#define TIMER_CTL0_CEN        PBL_BIT(0)
#define TIMER_DMAINTEN_CH3IE  PBL_BIT(4)
#define TIMER_INTF_CH3OF      PBL_BIT(12)
#define TIMER_SWEVG_UPG       PBL_BIT(0)
#define TIMER_CHCTL1_CH3MS_IN PBL_BIT(8)
#define TIMER_CHCTL2_CH3EN    PBL_BIT(12)

#define COUNT_MASK 0xffffU

// Periods hashed into a seed: a quarter of a bit is credited to each
#define SEED_PERIODS PBL_RNG_GD32_TIMER__SEED_PERIODS
// The first periods after the oscillator and the timer start
#define SKIP_PERIODS 4U
// The oscillator is nominally 40 kHz, and not trimmed
#define OSC_MIN_HZ 20000U
#define OSC_MAX_HZ 60000U
// Twice what the slowest oscillator takes
#define SEED_TIMEOUT_MS 100U
// What a source of a quarter of a bit per period reaches once in 2^20: equal periods in a row,
// and periods of a seed equal to its first
#define REPEAT_CUTOFF 81U
#define SHARE_CUTOFF  915U
// Blocks of words given out of a seed
#define RESEED_BLOCKS 4096U

#define DOMAIN_OUT 0x00U
#define DOMAIN_KEY 0x01U

static inline uint32_t prv_getreg(const struct pbl_rng_gd32_timer *rng, uint32_t offset) {
  return pbl_readl(rng->base + offset);
}

static inline void prv_putreg(const struct pbl_rng_gd32_timer *rng, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, rng->base + offset);
}

// memset() of memory that is not read again may be dropped
static void prv_wipe(void *buf, size_t len) {
  volatile uint8_t *p = buf;

  for (size_t i = 0U; i < len; i++) {
    p[i] = 0U;
  }
}

static void prv_stop(const struct pbl_rng_gd32_timer *rng) {
  prv_putreg(rng, TIMER_DMAINTEN_OFFSET, 0U);
  prv_putreg(rng, TIMER_CTL0_OFFSET, 0U);
}

void pbl_rng_gd32_timer_irq_handler(const struct pbl_rng_gd32_timer *rng) {
  struct pbl_rng_gd32_timer_state *state = rng->state;
  // Reading the capture clears its flag: an edge lost before it shows as an overcapture after
  uint32_t count = prv_getreg(rng, TIMER_CH3CV_OFFSET);
  bool lost = (prv_getreg(rng, TIMER_INTF_OFFSET) & TIMER_INTF_CH3OF) != 0U;
  uint32_t period;

  if (lost) {
    prv_putreg(rng, TIMER_INTF_OFFSET, ~TIMER_INTF_CH3OF);
  }

  if (state->left == 0U) {
    return;
  }

  period = (count - state->prev) & COUNT_MASK;
  state->prev = count;

  if (state->skip > 0U) {
    state->skip--;
    return;
  }

  // The count spans several periods
  if (lost) {
    return;
  }

  state->periods[SEED_PERIODS - state->left] = (uint16_t)period;
  state->left--;
  if (state->left == 0U) {
    prv_stop(rng);
    pbl_sem_give(&state->done);
  }
}

static int prv_capture(const struct pbl_rng_gd32_timer *rng) {
  struct pbl_rng_gd32_timer_state *state = rng->state;
  bool done;

  pbl_sem_reset(&state->done);
  // The first edge only starts a period
  state->skip = SKIP_PERIODS + 1U;
  state->left = SEED_PERIODS;

  prv_putreg(rng, TIMER_CTL0_OFFSET, 0U);
  prv_putreg(rng, TIMER_PSC_OFFSET, 0U);
  prv_putreg(rng, TIMER_CAR_OFFSET, COUNT_MASK);
  prv_putreg(rng, TIMER_CHCTL1_OFFSET, TIMER_CHCTL1_CH3MS_IN);
  prv_putreg(rng, TIMER_CHCTL2_OFFSET, TIMER_CHCTL2_CH3EN);
  prv_putreg(rng, TIMER_SWEVG_OFFSET, TIMER_SWEVG_UPG);
  prv_putreg(rng, TIMER_INTF_OFFSET, 0U);
  prv_putreg(rng, TIMER_DMAINTEN_OFFSET, TIMER_DMAINTEN_CH3IE);
  prv_putreg(rng, TIMER_CTL0_OFFSET, TIMER_CTL0_CEN);

  (void)pbl_sem_take(&state->done, PBL_MSEC(SEED_TIMEOUT_MS));

  pbl_irq_lock();
  done = state->left == 0U;
  state->left = 0U;
  prv_stop(rng);
  prv_putreg(rng, TIMER_CHCTL2_OFFSET, 0U);
  pbl_irq_clear_pending(rng->irq);
  pbl_irq_unlock();

  return done ? 0 : -ETIMEDOUT;
}

static int prv_check(const struct pbl_rng_gd32_timer_state *state, uint32_t min, uint32_t max) {
  uint32_t repeats = 0U, share = 0U;

  for (uint32_t i = 0U; i < SEED_PERIODS; i++) {
    uint32_t period = state->periods[i];

    if (period < min || period > max) {
      return -EIO;
    }

    repeats = (i > 0U && period == state->periods[i - 1U]) ? repeats + 1U : 1U;
    if (repeats >= REPEAT_CUTOFF) {
      return -EIO;
    }

    if (period == state->periods[0]) {
      share++;
    }
  }

  return (share >= SHARE_CUTOFF) ? -EIO : 0;
}

static int prv_periods(const struct pbl_rng_gd32_timer *rng) {
  uint64_t rate_mhz;
  uint32_t rate, max;
  int ret;

  ret = pbl_clk_get_rate(&rng->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  // The slowest oscillator has to fit the counter
  rate = (uint32_t)(rate_mhz / 1000U);
  max = rate / OSC_MIN_HZ;
  if (max > COUNT_MASK) {
    return -ENOTSUP;
  }

  ret = pbl_clk_enable(&rng->osc);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&rng->clk);
  if (ret != 0) {
    (void)pbl_clk_disable(&rng->osc);
    return ret;
  }

  ret = prv_capture(rng);

  (void)pbl_clk_disable(&rng->clk);
  (void)pbl_clk_disable(&rng->osc);

  if (ret != 0) {
    return ret;
  }

  return prv_check(rng->state, rate / OSC_MAX_HZ, max);
}

// The key stays as it is unless the periods were all taken, and pass the checks
static int prv_seed(const struct pbl_rng_gd32_timer *rng) {
  struct pbl_rng_gd32_timer_state *state = rng->state;
  struct pbl_sha256_ctx hash;
  int ret;

  ret = prv_periods(rng);
  if (ret == 0) {
    pbl_sha256_init(&hash);
    pbl_sha256_update(&hash, state->key, sizeof(state->key));
    pbl_sha256_update(&hash, state->periods, sizeof(state->periods));
    // Clears the hash
    pbl_sha256_final(&hash, state->key);
    state->blocks = 0U;
    state->avail = 0U;
    state->seeded = true;
  }

  prv_wipe(state->periods, sizeof(state->periods));

  return ret;
}

static void prv_derive(struct pbl_rng_gd32_timer_state *state, uint8_t domain, void *out) {
  struct pbl_sha256_ctx hash;

  pbl_sha256_init(&hash);
  pbl_sha256_update(&hash, &domain, sizeof(domain));
  pbl_sha256_update(&hash, state->key, sizeof(state->key));
  pbl_sha256_final(&hash, out);
}

static int prv_init(const struct pbl_rng *dev) {
  const struct pbl_rng_gd32_timer *rng =
      PBL_CONTAINER_OF(dev, const struct pbl_rng_gd32_timer, rng);
  int ret;

  pbl_mutex_init(&rng->state->lock);
  pbl_sem_init(&rng->state->done, 0U, 1U);

  ret = pbl_clk_enable(&rng->afio_clk);
  if (ret != 0) {
    return ret;
  }

  // The debug port field does not read back: it is written as the pin controller writes it
  pbl_modifyl(0U, AFIO_PCF0_TIMER4CH3_IREMAP | AFIO_PCF0_SWJ_CFG_MASK,
              rng->afio + GD32_AFIO_PCF0_OFFSET);

  pbl_irq_enable(rng->irq);

  return 0;
}

static int prv_read_word(const struct pbl_rng *dev, uint32_t *word) {
  const struct pbl_rng_gd32_timer *rng =
      PBL_CONTAINER_OF(dev, const struct pbl_rng_gd32_timer, rng);
  struct pbl_rng_gd32_timer_state *state = rng->state;
  int ret = 0;

  pbl_mutex_lock(&state->lock, PBL_FOREVER);

  if (state->avail == 0U) {
    if (!state->seeded || state->blocks >= RESEED_BLOCKS) {
      ret = prv_seed(rng);
    }
    if (ret == 0) {
      // The words of a block, then the key of the next: neither gives the key they come from
      prv_derive(state, DOMAIN_OUT, state->out);
      prv_derive(state, DOMAIN_KEY, state->key);
      state->avail = PBL_ARRAY_SIZE(state->out);
      state->blocks++;
    }
  }

  if (ret == 0) {
    state->avail--;
    *word = state->out[state->avail];
    state->out[state->avail] = 0U;
  }

  pbl_mutex_unlock(&state->lock);

  if (ret != 0) {
    PBL_LOG_ERR("No seed: %d", ret);
  }

  return ret;
}

const struct pbl_rng_ops pbl_rng_gd32_timer_ops = {
  .init = prv_init,
  .read_word = prv_read_word,
};

#include PBL_DT_INSTANCES(gd_gd32e507_timer_irc40k)
