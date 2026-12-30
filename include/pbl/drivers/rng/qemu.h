/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/rng/driver.h>

/**
 * @defgroup drivers_rng_qemu QEMU
 * @ingroup drivers_rng
 * @brief QEMU random number generator. QEMU emulates no generator, so it returns a fixed word.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_rng pbl_rng_qemu;
/** @endcond */

/** @brief The QEMU random number generator. */
#define QEMU_RNG (&pbl_rng_qemu)

/** @} */
