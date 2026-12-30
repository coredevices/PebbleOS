/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/services/hrm/hrm_manager.h>

/**
 * @defgroup services_hrm_sim Simulator HRM backend
 * @ingroup services_hrm
 * @brief Heart rate backend measuring the pulse of the simulated PPG front end.
 * @{
 */

/**
 * @brief Simulate a wrist with the given heart rate and signal quality.
 *
 * The simulated front end produces the pulse and the backend measures it back, so the reading
 * follows after a few beats.
 *
 * @param bpm Heart rate, in beats per minute.
 * @param grade Signal grade, 0 (worst) to 4 (excellent); negative removes the wrist.
 */
void hrm_sim_set_heart_rate(uint8_t bpm, int8_t grade);

/** @} */
