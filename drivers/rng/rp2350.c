/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/rng/driver.h>
#include <pbl/drivers/rng/rp2350.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

#include <hardware/rp2350_trng.h>

PBL_LOG_MODULE_DEFINE(driver_rng_rp2350, CONFIG_DRIVER_RNG_LOG_LEVEL);

#define EHR_WORDS       PBL_RNG_RP2350_EHR_WORDS
#define SAMPLE_CYCLES   100U
#define TRNG_TIMEOUT_US 5000U
#define MAX_ATTEMPTS    8U

static inline uint32_t prv_getreg(const struct pbl_rng_rp2350 *rng, uint32_t offset) {
  return pbl_readl(rng->base + offset);
}

static inline void prv_putreg(const struct pbl_rng_rp2350 *rng, uint32_t offset, uint32_t value) {
  pbl_writel(value, rng->base + offset);
}

static int prv_configure(const struct pbl_rng_rp2350 *rng) {
  int ret;

  prv_putreg(rng, RP2350_TRNG_SW_RESET_OFFSET, RP2350_TRNG_SW_RESET);
  pbl_busy_wait_us(1U);

  ret = PBL_POLL_BUSY_US((prv_getreg(rng, RP2350_TRNG_BUSY_OFFSET) & RP2350_TRNG_BUSY) == 0U, 1U,
                         TRNG_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(rng, RP2350_TRNG_RNG_IMR_OFFSET, RP2350_TRNG_INT_ALL);
  prv_putreg(rng, RP2350_TRNG_SAMPLE_CNT1_OFFSET, SAMPLE_CYCLES);
  prv_putreg(rng, RP2350_TRNG_CONFIG_OFFSET, 0U);
  prv_putreg(rng, RP2350_TRNG_DEBUG_CONTROL_OFFSET, 0U);
  prv_putreg(rng, RP2350_TRNG_RNG_ICR_OFFSET, RP2350_TRNG_INT_ALL);

  return 0;
}

static int prv_fill(const struct pbl_rng_rp2350 *rng) {
  struct pbl_rng_rp2350_state *state = rng->state;
  int ret = -EIO;

  prv_putreg(rng, RP2350_TRNG_RNG_ICR_OFFSET, RP2350_TRNG_INT_ALL);
  prv_putreg(rng, RP2350_TRNG_RND_SOURCE_ENABLE_OFFSET, RP2350_TRNG_RND_SOURCE_EN);

  for (uint32_t attempt = 0U; attempt < MAX_ATTEMPTS; attempt++) {
    uint32_t isr = 0U;
    int status = PBL_POLL_BUSY_US(
        ((isr = prv_getreg(rng, RP2350_TRNG_RNG_ISR_OFFSET)) & RP2350_TRNG_INT_ALL) != 0U, 1U,
        TRNG_TIMEOUT_US);
    if (status != 0) {
      ret = status;
      break;
    }

    if ((isr & RP2350_TRNG_INT_AUTOCORR_ERR) != 0U) {
      // AUTOCORR_ERR sticks until SW_RESET, which also clears configuration registers.
      status = prv_configure(rng);
      if (status != 0) {
        ret = status;
        break;
      }
      prv_putreg(rng, RP2350_TRNG_RND_SOURCE_ENABLE_OFFSET, RP2350_TRNG_RND_SOURCE_EN);
      continue;
    }

    uint32_t errs = isr & (RP2350_TRNG_INT_VN_ERR | RP2350_TRNG_INT_CRNGT_ERR);
    if (errs != 0U) {
      prv_putreg(rng, RP2350_TRNG_RNG_ICR_OFFSET, errs);
    }

    if ((prv_getreg(rng, RP2350_TRNG_VALID_OFFSET) & RP2350_TRNG_VALID_EHR_VALID) == 0U) {
      continue;
    }

    for (uint32_t i = 0U; i < EHR_WORDS; i++) {
      state->cache[i] = prv_getreg(rng, RP2350_TRNG_EHR_DATA_OFFSET(i));
    }
    state->count = EHR_WORDS;
    ret = 0;
    break;
  }

  prv_putreg(rng, RP2350_TRNG_RND_SOURCE_ENABLE_OFFSET, 0U);
  prv_putreg(rng, RP2350_TRNG_RNG_ICR_OFFSET, RP2350_TRNG_INT_ALL);

  return ret;
}

static int prv_init(const struct pbl_rng *dev) {
  const struct pbl_rng_rp2350 *rng = PBL_CONTAINER_OF(dev, const struct pbl_rng_rp2350, rng);
  int ret;

  pbl_mutex_init(&rng->state->lock);

  ret = pbl_reset_reset(&rng->rst);
  if (ret == 0) {
    ret = prv_configure(rng);
  }

  return ret;
}

static int prv_read_word(const struct pbl_rng *dev, uint32_t *word) {
  const struct pbl_rng_rp2350 *rng = PBL_CONTAINER_OF(dev, const struct pbl_rng_rp2350, rng);
  struct pbl_rng_rp2350_state *state = rng->state;
  int ret = 0;

  pbl_mutex_lock(&state->lock, PBL_FOREVER);
  if (state->count == 0U) {
    ret = prv_fill(rng);
  }
  if (ret == 0) {
    state->count--;
    *word = state->cache[state->count];
    state->cache[state->count] = 0U;
  }
  pbl_mutex_unlock(&state->lock);

  if (ret != 0) {
    PBL_LOG_ERR("Random number generation failed: %d", ret);
  }

  return ret;
}

const struct pbl_rng_ops pbl_rng_rp2350_ops = {
  .init = prv_init,
  .read_word = prv_read_word,
};

#include PBL_DT_INSTANCES(raspberrypi_rp2350_trng)
