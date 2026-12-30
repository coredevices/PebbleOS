/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/mfd/nrf_cracen.h>
#include <pbl/drivers/rng/driver.h>
#include <pbl/drivers/rng/nrf_cracen.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/nrf54l_cracen.h>

PBL_LOG_MODULE_DEFINE(driver_rng_nrf_cracen, CONFIG_DRIVER_RNG_LOG_LEVEL);

#define INIT_WAIT_CYCLES 512U
#define NB128BITBLOCKS   4U

// The first words of each run key the conditioning function
#define KEY_WORDS   4U
#define CACHE_WORDS PBL_RNG_NRF_CRACEN_CACHE_WORDS

// Covers the start-up health tests, which take 33 ms on the nRF54LM20A
#define TIMEOUT_US 100000U
#define ATTEMPTS   3U

static inline uint32_t prv_getreg(const struct pbl_rng_nrf_cracen *rng, uint32_t offset) {
  return pbl_readl(rng->cracen->core + offset);
}

static inline void prv_putreg(const struct pbl_rng_nrf_cracen *rng, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, rng->cracen->core + offset);
}

static int prv_wait_words(const struct pbl_rng_nrf_cracen *rng, uint32_t words) {
  uint32_t state;
  int ret;

  ret =
      PBL_POLL_BUSY_US(((state = PBL_FIELD_GET(CRACEN_RNG_STATUS_STATE_MASK,
                                               prv_getreg(rng, NRF54L_CRACEN_RNG_STATUS_OFFSET))) ==
                        CRACEN_RNG_STATUS_STATE_ERROR) ||
                           ((state != CRACEN_RNG_STATUS_STATE_RESET) &&
                            (prv_getreg(rng, NRF54L_CRACEN_RNG_FIFOLEVEL_OFFSET) >= words)),
                       1U, TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  return state == CRACEN_RNG_STATUS_STATE_ERROR ? -EIO : 0;
}

static int prv_fill(const struct pbl_rng_nrf_cracen *rng) {
  struct pbl_rng_nrf_cracen_state *state = rng->state;
  int ret;

  prv_putreg(rng, NRF54L_CRACEN_RNG_CONTROL_OFFSET, CRACEN_RNG_CONTROL_SOFTRST);
#ifdef CONFIG_SOC_NRF54L15
  // The generator of the nRF54LM20A has none of these, and warms up for as long out of reset
  prv_putreg(rng, NRF54L_CRACEN_RNG_SWOFFTMRVAL_OFFSET, 0U);
  prv_putreg(rng, NRF54L_CRACEN_RNG_CLKDIV_OFFSET, 0U);
  prv_putreg(rng, NRF54L_CRACEN_RNG_INITWAITVAL_OFFSET, INIT_WAIT_CYCLES);
#endif
  prv_putreg(rng, NRF54L_CRACEN_RNG_CONTROL_OFFSET,
             CRACEN_RNG_CONTROL_ENABLE |
                 PBL_FIELD_PREP(CRACEN_RNG_CONTROL_NB128BITBLOCKS_MASK, NB128BITBLOCKS));

  ret = prv_wait_words(rng, KEY_WORDS);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < KEY_WORDS; i++) {
    prv_putreg(rng, NRF54L_CRACEN_RNG_KEY_OFFSET(i),
               prv_getreg(rng, NRF54L_CRACEN_RNG_FIFO_OFFSET));
  }

  ret = prv_wait_words(rng, CACHE_WORDS);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < CACHE_WORDS; i++) {
    state->cache[i] = prv_getreg(rng, NRF54L_CRACEN_RNG_FIFO_OFFSET);
  }
  state->count = CACHE_WORDS;

  return 0;
}

static int prv_read_word(const struct pbl_rng *rng, uint32_t *word) {
  const struct pbl_rng_nrf_cracen *cracen_rng =
      PBL_CONTAINER_OF(rng, const struct pbl_rng_nrf_cracen, rng);
  struct pbl_rng_nrf_cracen_state *state = cracen_rng->state;
  int ret = 0;

  pbl_irq_lock();

  if (state->count == 0U) {
    ret = -EIO;
    pbl_mfd_nrf_cracen_enable(cracen_rng->cracen, CRACEN_ENABLE_RNG);
    for (uint32_t attempt = 0U; attempt < ATTEMPTS && ret != 0; attempt++) {
      ret = prv_fill(cracen_rng);
    }
    pbl_mfd_nrf_cracen_disable(cracen_rng->cracen, CRACEN_ENABLE_RNG);
  }

  if (ret == 0) {
    state->count--;
    *word = state->cache[state->count];
    state->cache[state->count] = 0U;
  }

  pbl_irq_unlock();

  if (ret != 0) {
    PBL_LOG_ERR("Random number generation failed: %d", ret);
  }

  return ret;
}

const struct pbl_rng_ops pbl_rng_nrf_cracen_ops = {
  .read_word = prv_read_word,
};

#include PBL_DT_INSTANCES(nordic_nrf54l15_cracen_rng)
