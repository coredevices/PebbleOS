/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/rng.h>

/**
 * @defgroup drivers_rng_driver RNG drivers
 * @ingroup drivers_rng
 * @brief Interface for random number generator drivers.
 *
 * A driver embeds a struct pbl_rng in its instance, sets it up with PBL_RNG_STATE_DEFINE() and
 * PBL_RNG_INIT(), and implements the struct pbl_rng_ops the class calls.
 * @{
 */

/** @brief Random number generator driver operations. */
struct pbl_rng_ops {
  /** Optional. Bring the hardware up. */
  int (*init)(const struct pbl_rng *rng);
  /** Generate a random word. */
  int (*read_word)(const struct pbl_rng *rng, uint32_t *word);
};

/** @brief Random number generator. */
struct pbl_rng {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_rng_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_rng_class;
int pbl_rng_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of a random number generator.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_RNG_STATE_DEFINE(sym) PBL_DEVICE_STATE_DEFINE(sym)

/**
 * @brief Initialize a struct pbl_rng.
 *
 * @param sym Symbol of the instance, as passed to PBL_RNG_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_RNG_INIT(sym, _name, _parent, _ops)                                          \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_rng_dev_init, _parent, &pbl_rng_class), \
    .ops = (_ops),                                                                       \
  }

/** @} */
