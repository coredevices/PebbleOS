/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/timer/driver.h>

/**
 * @defgroup drivers_timer_posix POSIX timer
 * @ingroup drivers_timer
 * @brief Clock source and clock event device on the host monotonic clock.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_clocksource pbl_timer_posix_cs;
extern const struct pbl_clockevent pbl_timer_posix_ce;
/** @endcond */

/** @brief The host clock source. */
#define POSIX_CLOCKSOURCE (&pbl_timer_posix_cs)

/** @brief The host clock event device. */
#define POSIX_CLOCKEVENT (&pbl_timer_posix_ce)

/** @} */
