/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/rng/driver.h>

/**
 * @defgroup drivers_rng_posix POSIX
 * @ingroup drivers_rng
 * @brief Random number generator of the host.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rng pbl_rng_posix;
/** @endcond */

/** @brief The host random number generator. */
#define POSIX_RNG (&pbl_rng_posix)

/** @} */
