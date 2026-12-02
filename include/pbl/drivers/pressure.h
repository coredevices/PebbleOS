/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

/**
 * @defgroup drivers_pressure Pressure sensor
 * @ingroup drivers
 * @brief Barometric pressure sensor class.
 *
 * A pressure sensor is a struct pbl_pressure device. Each read runs one conversion; the sensor
 * sleeps in between. Every call into the driver runs with the device lock held, a recursive mutex.
 *
 * @code{.c}
 * uint32_t pa;
 *
 * if (pbl_pressure_read(PRESSURE, &pa) == 0) {
 *   // pa is in pascals
 * }
 * @endcode
 * @{
 */

struct pbl_pressure;

/** @brief The board's barometric pressure sensor. */
extern const struct pbl_pressure *const PRESSURE;

/**
 * @brief Measure the pressure.
 *
 * Runs one conversion, which takes tens of milliseconds and sleeps the caller.
 *
 * @param pressure Pressure sensor.
 * @param[out] pa Pressure in pascals.
 * @return 0, -ENODEV if the sensor is not ready, -ETIMEDOUT if the conversion timed out, or a
 *         negative errno.
 */
int pbl_pressure_read(const struct pbl_pressure *pressure, uint32_t *pa);

/** @} */
