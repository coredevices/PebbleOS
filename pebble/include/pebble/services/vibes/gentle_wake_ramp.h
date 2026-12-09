/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

/**
 * @defgroup services_vibes_vibe_intensity Vibe intensity
 * @ingroup services_vibes
 * @brief Gentle wake ramps: how much of an alarm's own strength to vibrate at over time.
 *
 * A gentle wake alarm plays its usual vibration pattern, at
 * @ref GENTLE_WAKE_RAMP_START_PERCENT of its strength at first, growing to all of it after
 * @ref ALARM_GENTLE_WAKE_RAMP_S. The pattern and its timing do not change, so the alarm still
 * sounds like an alarm: only how hard it vibrates grows.
 * @{
 */

/** @brief Strength a gentle wake alarm starts at, as a percentage of its own. */
#define GENTLE_WAKE_RAMP_START_PERCENT (25)

/**
 * @brief Get the strength an alarm vibrates at, as a percentage of its own.
 *
 * Grows linearly from @ref GENTLE_WAKE_RAMP_START_PERCENT to all of it.
 *
 * @param elapsed_s Seconds since the alarm started ringing.
 * @return Percentage, @ref GENTLE_WAKE_RAMP_START_PERCENT to 100.
 */
uint8_t gentle_wake_ramp_get_percent(unsigned int elapsed_s);

/** @} */
