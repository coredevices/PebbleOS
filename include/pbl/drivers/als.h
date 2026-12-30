/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

/**
 * @defgroup drivers_als Ambient light sensor
 * @ingroup drivers
 * @brief Ambient light sensor (ALS) class.
 *
 * An ambient light sensor is a struct pbl_als device. Readings are raw counts between 0 and
 * #PBL_ALS_LEVEL_MAX; a calibrated instance converts them to lux with pbl_als_to_lux().
 *
 * Sampling is controlled by two reference counts kept by the class: a consumer that will read the
 * sensor soon primes it, and code that would disturb the reading (e.g. backlight bleed-through)
 * suspends it. The driver is told whenever the resulting state changes, and samples while primed
 * and not suspended.
 *
 * Every call into the driver runs with the device lock held, a recursive mutex.
 *
 * @code{.c}
 * uint32_t level;
 *
 * pbl_als_prime(ALS);
 * ...
 * if (pbl_als_read(ALS, &level) == 0) {
 *   uint32_t lux = pbl_als_to_lux(ALS, level);
 * }
 * pbl_als_release(ALS);
 * @endcode
 * @{
 */

/** @brief Upper bound of the raw light level scale (@c CONFIG_ALS_BITS bits). */
#ifdef CONFIG_ALS_BITS
#define PBL_ALS_LEVEL_MAX (1U << CONFIG_ALS_BITS)
#else
#define PBL_ALS_LEVEL_MAX 0U
#endif

struct pbl_als;

/**
 * @brief Raw count to lux calibration: lux = (raw - offset) * num / den.
 *
 * Covers the sensor and the optical path in front of it, so it belongs to the board.
 */
struct pbl_als_scale {
  /** Dark offset, in raw counts. */
  uint32_t offset;
  /** Numerator. */
  uint32_t num;
  /** Denominator. */
  uint32_t den;
};

/** @brief The board's ambient light sensor. */
extern const struct pbl_als *const ALS;

/**
 * @brief Check whether the sensor is ready.
 *
 * @param als Ambient light sensor.
 * @return true if the sensor came up.
 */
bool pbl_als_is_ready(const struct pbl_als *als);

/**
 * @brief Read the light level.
 *
 * @param als Ambient light sensor.
 * @param[out] level Raw light level between 0 and #PBL_ALS_LEVEL_MAX.
 * @return 0, -ENODEV if the sensor is not ready, or a negative errno.
 */
int pbl_als_read(const struct pbl_als *als, uint32_t *level);

/**
 * @brief Announce that readings will be wanted soon.
 *
 * Reference counted; balance with pbl_als_release(). Lets drivers that sample continuously start
 * ahead of the first read. Does nothing if the sensor is not ready.
 *
 * @param als Ambient light sensor.
 */
void pbl_als_prime(const struct pbl_als *als);

/**
 * @brief Drop a reference taken with pbl_als_prime().
 *
 * @param als Ambient light sensor.
 */
void pbl_als_release(const struct pbl_als *als);

/**
 * @brief Stop sampling until the matching pbl_als_resume().
 *
 * Reference counted. Used while something disturbs the sensor, e.g. backlight bleed-through. Does
 * nothing if the sensor is not ready.
 *
 * @param als Ambient light sensor.
 */
void pbl_als_suspend(const struct pbl_als *als);

/**
 * @brief Drop a reference taken with pbl_als_suspend().
 *
 * @param als Ambient light sensor.
 */
void pbl_als_resume(const struct pbl_als *als);

/**
 * @brief Check whether the sensor is calibrated to lux.
 *
 * @param als Ambient light sensor.
 * @return true if pbl_als_to_lux() converts to lux.
 */
bool pbl_als_has_lux(const struct pbl_als *als);

/**
 * @brief Convert a light level to lux.
 *
 * On uncalibrated sensors the level is returned unchanged, so callers can use the result
 * unconditionally.
 *
 * @param als Ambient light sensor.
 * @param level Light level, after screen compensation if any.
 * @return Light level in lux, or @p level if uncalibrated.
 */
uint32_t pbl_als_to_lux(const struct pbl_als *als, uint32_t level);

/** @} */
