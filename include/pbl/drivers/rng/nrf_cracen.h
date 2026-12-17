/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/mfd/nrf_cracen.h>
#include <pbl/drivers/rng/driver.h>

/**
 * @defgroup drivers_rng_nrf_cracen Nordic nRF54L CRACEN
 * @ingroup drivers_rng
 * @brief True random number generator of the CRACEN, a part of its core.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_RNG_NRF_CRACEN_CACHE_WORDS 8U
/** @endcond */

/** @brief Random number generator runtime state. */
struct pbl_rng_nrf_cracen_state {
  /** Words generated, not yet read. */
  uint32_t cache[PBL_RNG_NRF_CRACEN_CACHE_WORDS];
  /** Words in the cache. */
  uint32_t count;
};

/** @brief Random number generator of the CRACEN. */
struct pbl_rng_nrf_cracen {
  /** Random number generator. */
  struct pbl_rng rng;
  /** Runtime state. */
  struct pbl_rng_nrf_cracen_state *state;
  /** CRACEN core. */
  const struct pbl_mfd_nrf_cracen *cracen;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rng_ops pbl_rng_nrf_cracen_ops;
/** @endcond */

/**
 * @brief Define the random number generator of a CRACEN.
 *
 * @param sym Symbol of the device.
 * @param _cracen CRACEN core, the parent.
 */
#define PBL_RNG_NRF_CRACEN_DEFINE(sym, _cracen)                                \
  PBL_RNG_STATE_DEFINE(sym);                                                   \
  static struct pbl_rng_nrf_cracen_state sym##_nrf_cracen_state;               \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rng_nrf_cracen, struct pbl_rng, rng) = { \
    .rng = PBL_RNG_INIT(sym, "rng", &(_cracen)->dev, &pbl_rng_nrf_cracen_ops), \
    .state = &sym##_nrf_cracen_state,                                          \
    .cracen = (_cracen),                                                       \
  }

/** @} */
