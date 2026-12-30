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

/** @brief The board's random number generator. */
extern const struct pbl_rng *const RNG;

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
