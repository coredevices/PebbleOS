/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

/**
 * @defgroup drivers_temp Temperature sensor
 * @ingroup drivers
 * @brief Temperature sensor class.
 *
 * A temperature sensor is a struct pbl_temp device. Every call into the driver runs with the
 * device lock held, a recursive mutex.
 *
 * @code{.c}
 * int32_t temp;
 *
 * if (pbl_temp_read(DIE_TEMP, &temp) == 0) {
 *   // temp is in millidegrees Celsius
 * }
 * @endcode
 * @{
 */

struct pbl_temp;

/** @brief The board's die temperature sensor. */
extern const struct pbl_temp *const DIE_TEMP;

/**
 * @brief Read the temperature.
 *
 * @warning The sensor may not be calibrated: do not rely on the reading as an accurate absolute
 * temperature.
 *
 * @param temp Temperature sensor.
 * @param[out] millicelsius Temperature in millidegrees Celsius.
 * @return 0, -ENODEV if the sensor is not ready, -ETIMEDOUT if the conversion timed out, or a
 *         negative errno.
 */
int pbl_temp_read(const struct pbl_temp *temp, int32_t *millicelsius);

/** @} */
