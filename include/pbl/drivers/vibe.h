/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_vibe Vibration motor
 * @ingroup drivers
 * @brief Vibration motor class.
 *
 * A vibration motor is a struct pbl_vibe device. Every call into the driver runs with the device
 * lock held, a recursive mutex.
 *
 * @code{.c}
 * pbl_vibe_start(VIBE, VIBE_STRENGTH_MAX);
 * // ...
 * pbl_vibe_stop(VIBE);
 * @endcode
 * @{
 */

/** @brief Full power. */
#define VIBE_STRENGTH_MAX 100
/** @brief Full reverse, for drivers that can brake. */
#define VIBE_STRENGTH_MIN -100
/** @brief Stopped. */
#define VIBE_STRENGTH_OFF 0

/** @brief Calibration value of a driver that keeps nothing to persist. */
#define PBL_VIBE_CALIBRATION_NONE 0xFFU

struct pbl_vibe;

/** @brief The board's vibration motor. */
extern const struct pbl_vibe *const VIBE;

/**
 * @brief Drive the motor, starting it if stopped.
 *
 * Drivers without reverse drive use the absolute value of @p strength.
 *
 * @param vibe Vibration motor.
 * @param strength Strength from @ref VIBE_STRENGTH_MIN to @ref VIBE_STRENGTH_MAX.
 * @return 0, -ENODEV if the motor is not ready, or a negative errno.
 */
int pbl_vibe_start(const struct pbl_vibe *vibe, int8_t strength);

/**
 * @brief Stop the motor.
 *
 * @param vibe Vibration motor.
 * @return 0, -ENODEV if the motor is not ready, or a negative errno.
 */
int pbl_vibe_stop(const struct pbl_vibe *vibe);

/**
 * @brief Get the strength that brakes the motor to a stop.
 *
 * @param vibe Vibration motor.
 * @return Braking strength, @ref VIBE_STRENGTH_OFF if the driver does not brake this way.
 */
int8_t pbl_vibe_get_braking_strength(const struct pbl_vibe *vibe);

/**
 * @brief Calibrate the motor driver.
 *
 * @param vibe Vibration motor.
 * @param[out] cali Value to persist and later pass to pbl_vibe_set_calibration(), or
 *                  @ref PBL_VIBE_CALIBRATION_NONE.
 * @return 0, -ENOTSUP if the driver cannot calibrate, -ENODEV if the motor is not ready, or a
 *         negative errno.
 */
int pbl_vibe_calibrate(const struct pbl_vibe *vibe, uint8_t *cali);

/**
 * @brief Apply a calibration value returned by pbl_vibe_calibrate().
 *
 * @param vibe Vibration motor.
 * @param cali Calibration value.
 * @return 0, -ENOTSUP if the driver cannot calibrate, -ENODEV if the motor is not ready, or a
 *         negative errno.
 */
int pbl_vibe_set_calibration(const struct pbl_vibe *vibe, uint8_t cali);

/** @} */
