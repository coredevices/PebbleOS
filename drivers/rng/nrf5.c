/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/rng/driver.h>
#include <pbl/drivers/rng/nrf5.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

#include <hardware/nrf52_rng.h>

static inline uint32_t prv_getreg(const struct pbl_rng_nrf5 *nrf5, uint32_t offset) {
  return pbl_readl(nrf5->base + offset);
}

static inline void prv_putreg(const struct pbl_rng_nrf5 *nrf5, uint32_t offset, uint32_t value) {
  pbl_writel(value, nrf5->base + offset);
}

void pbl_rng_nrf5_irq_handler(const struct pbl_rng_nrf5 *nrf5) {
  struct pbl_rng_nrf5_state *state = nrf5->state;

  if (prv_getreg(nrf5, NRF52_RNG_EVENTS_VALRDY_OFFSET) == 0U) {
    return;
  }

  prv_putreg(nrf5, NRF52_RNG_EVENTS_VALRDY_OFFSET, 0U);
  // Read back so the clear lands before the handler returns.
  (void)prv_getreg(nrf5, NRF52_RNG_EVENTS_VALRDY_OFFSET);

  state->cache[state->in] = prv_getreg(nrf5, NRF52_RNG_VALUE_OFFSET) & RNG_VALUE_MASK;
  state->in = (state->in + 1U) % PBL_RNG_NRF5_CACHE_SIZE;
  state->count++;

  if (state->count == PBL_RNG_NRF5_CACHE_SIZE) {
    prv_putreg(nrf5, NRF52_RNG_TASKS_STOP_OFFSET, 1U);
  }
}

static int prv_init(const struct pbl_rng *rng) {
  const struct pbl_rng_nrf5 *nrf5 = PBL_CONTAINER_OF(rng, const struct pbl_rng_nrf5, rng);

  prv_putreg(nrf5, NRF52_RNG_CONFIG_OFFSET, RNG_CONFIG_DERCEN);
  prv_putreg(nrf5, NRF52_RNG_EVENTS_VALRDY_OFFSET, 0U);
  prv_putreg(nrf5, NRF52_RNG_INTENSET_OFFSET, RNG_INT_VALRDY);
  pbl_irq_enable(nrf5->irq);

  return 0;
}

static int prv_read_word(const struct pbl_rng *rng, uint32_t *word) {
  const struct pbl_rng_nrf5 *nrf5 = PBL_CONTAINER_OF(rng, const struct pbl_rng_nrf5, rng);
  struct pbl_rng_nrf5_state *state = nrf5->state;
  uint8_t *out = (uint8_t *)word;
  size_t n = 0U;

  while (n < sizeof(*word)) {
    pbl_irq_lock();
    while ((state->count > 0U) && (n < sizeof(*word))) {
      out[n++] = state->cache[state->out];
      state->out = (state->out + 1U) % PBL_RNG_NRF5_CACHE_SIZE;
      state->count--;
    }
    prv_putreg(nrf5, NRF52_RNG_TASKS_START_OFFSET, 1U);
    pbl_irq_unlock();
  }

  return 0;
}

const struct pbl_rng_ops pbl_rng_nrf5_ops = {
  .init = prv_init,
  .read_word = prv_read_word,
};

#include PBL_DT_INSTANCES(nordic_nrf52832_rng)
