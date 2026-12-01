/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_rng RNG
 * @ingroup drivers
 * @brief Random number generator class.
 *
 * A random number generator is a struct pbl_rng device, giving random words from a hardware
 * entropy source.
 *
 * @code{.c}
 * uint8_t key[16];
 *
 * if (pbl_rng_read(RNG, key, sizeof(key)) == 0) {
 *   // key is random
 * }
 * @endcode
 * @{
 */

struct pbl_rng;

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

/** @brief The board's random number generator. */
extern const struct pbl_rng *const RNG;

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

/**
 * @brief Fill a buffer with random bytes.
 *
 * @param rng Random number generator.
 * @param[out] buf Buffer.
 * @param len Length of @p buf, in bytes.
 * @return 0, -ENODEV if the generator is not ready, or a negative errno.
 */
int pbl_rng_read(const struct pbl_rng *rng, void *buf, size_t len);

/** @} */
