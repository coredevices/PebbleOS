/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/haptics.h>

/**
 * @defgroup drivers_haptics_sim Simulator
 * @ingroup drivers_haptics
 * @brief Simulated haptic actuator, reporting its amplitude to an observer.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_haptics pbl_haptics_sim;
/** @endcond */

/** @brief The simulated haptic actuator. */
#define SIM_HAPTICS (&pbl_haptics_sim)

/**
 * @brief Amplitude change observer.
 *
 * Called with the device lock held.
 *
 * @param haptics Device.
 * @param amplitude New amplitude, 0 when off.
 * @param arg Argument passed to pbl_haptics_sim_set_observer().
 */
typedef void (*pbl_haptics_sim_observer_t)(const struct pbl_haptics *haptics, uint8_t amplitude,
                                           void *arg);

/**
 * @brief Set the observer called whenever the amplitude changes.
 *
 * @param haptics Device.
 * @param observer Observer, or NULL for none.
 * @param arg Argument passed to @p observer.
 */
void pbl_haptics_sim_set_observer(const struct pbl_haptics *haptics,
                                  pbl_haptics_sim_observer_t observer, void *arg);

/**
 * @brief Get the amplitude.
 *
 * @param haptics Device.
 * @return Amplitude, 0 when off.
 */
uint8_t pbl_haptics_sim_get_amplitude(const struct pbl_haptics *haptics);

/** @} */
