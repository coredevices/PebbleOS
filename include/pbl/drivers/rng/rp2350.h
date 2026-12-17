/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/reset.h>
#include <pbl/drivers/rng/driver.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_rng_rp2350 RP2350 TRNG
 * @ingroup drivers_rng
 * @brief True random number generator of the RP2350.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_RNG_RP2350_EHR_WORDS 6U

struct pbl_rng_rp2350_state {
  struct pbl_mutex lock;
  uint32_t cache[PBL_RNG_RP2350_EHR_WORDS];
  uint32_t count;
};
/** @endcond */

/** @brief TRNG. */
struct pbl_rng_rp2350 {
  /** Random number generator. */
  struct pbl_rng rng;
  /** Runtime state. */
  struct pbl_rng_rp2350_state *state;
  /** Registers. */
  uintptr_t base;
  /** Reset line. */
  struct pbl_reset rst;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rng_ops pbl_rng_rp2350_ops;
/** @endcond */

/**
 * @brief Define the TRNG.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _base Registers.
 * @param _rst Reset line, from PBL_RESET().
 */
#define PBL_RNG_RP2350_DEFINE(sym, _name, _base, _rst)                     \
  PBL_RNG_STATE_DEFINE(sym);                                               \
  static struct pbl_rng_rp2350_state sym##_rp2350_state;                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_rng_rp2350, struct pbl_rng, rng) = { \
    .rng = PBL_RNG_INIT(sym, _name, nullptr, &pbl_rng_rp2350_ops),         \
    .state = &sym##_rp2350_state,                                          \
    .base = (_base),                                                       \
    .rst = _rst,                                                           \
  }

/** @} */
