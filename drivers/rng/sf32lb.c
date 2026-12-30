/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/rng/driver.h>
#include <pbl/drivers/rng/sf32lb.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_trng.h>

PBL_LOG_MODULE_DEFINE(driver_rng, CONFIG_DRIVER_RNG_LOG_LEVEL);

#define TRNG_TIMEOUT_US 3000U

static inline uint32_t prv_getreg(const struct pbl_rng_sf32lb *trng, uint32_t offset) {
  return pbl_readl(trng->base + offset);
}

static inline void prv_putreg(const struct pbl_rng_sf32lb *trng, uint32_t offset, uint32_t value) {
  pbl_writel(value, trng->base + offset);
}

static int prv_generate(const struct pbl_rng_sf32lb *trng, uint32_t cmd, uint32_t valid,
                        uint32_t offset, uint32_t *out) {
  prv_putreg(trng, SF32LB52_TRNG_CTRL_OFFSET, cmd);

  int ret = PBL_POLL_BUSY_US((prv_getreg(trng, SF32LB52_TRNG_STAT_OFFSET) & valid) != 0U, 1U,
                             TRNG_TIMEOUT_US);
  if (ret < 0) {
    return ret;
  }

  *out = prv_getreg(trng, offset);

  return 0;
}

static int prv_init(const struct pbl_rng *rng) {
  const struct pbl_rng_sf32lb *trng = PBL_CONTAINER_OF(rng, const struct pbl_rng_sf32lb, rng);
  uint32_t seed;
  int ret;

  ret = pbl_clk_enable(&trng->clk);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(trng, SF32LB52_TRNG_CTRL_OFFSET,
             prv_getreg(trng, SF32LB52_TRNG_CTRL_OFFSET) &
                 ~(TRNG_CTRL_GEN_SEED_STOP | TRNG_CTRL_GEN_RAND_NUM_STOP));

  ret = prv_generate(trng, TRNG_CTRL_GEN_SEED_START, TRNG_STAT_SEED_VALID,
                     SF32LB52_TRNG_RAND_SEED_OFFSET(0), &seed);

  pbl_clk_disable(&trng->clk);

  return ret;
}

static int prv_read_word(const struct pbl_rng *rng, uint32_t *word) {
  const struct pbl_rng_sf32lb *trng = PBL_CONTAINER_OF(rng, const struct pbl_rng_sf32lb, rng);
  int ret;

  ret = pbl_clk_enable(&trng->clk);
  if (ret != 0) {
    return ret;
  }

  ret = prv_generate(trng, TRNG_CTRL_GEN_RAND_NUM_START, TRNG_STAT_RAND_NUM_VALID,
                     SF32LB52_TRNG_RAND_NUM_OFFSET(0), word);
  if (ret != 0) {
    PBL_LOG_ERR("Random number generation failed: %d", ret);
  }

  pbl_clk_disable(&trng->clk);

  return ret;
}

const struct pbl_rng_ops pbl_rng_sf32lb_ops = {
  .init = prv_init,
  .read_word = prv_read_word,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_trng)
