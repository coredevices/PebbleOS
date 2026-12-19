/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pebble/api/compass_service.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/services/battery/battery_monitor.h>

/**
 * @defgroup services_ecompass Compass
 * @ingroup services
 * @brief Magnetometer-based compass heading.
 *
 * While a task subscribes to @ref ecompass_heading_chan, the magnetometer and accelerometer
 * are sampled and each tilt-compensated magnetic heading is published to them, packed in the data
 * with the calibration status (ecompass_heading_pack()). Hard iron
 * correction is calibrated on the fly, first at a higher sampling rate for a few minutes;
 * calibration is suspended while the charger is plugged in and restarted once unplugged.
 * The heading types shared with the app SDK (CompassHeading, CompassStatus,
 * CompassHeadingData) are documented in the SDK.
 * @{
 */

/** @brief Headings. Data: ecompass_heading_pack(). */
PBL_WIRE_CHANNEL_DECLARE(ecompass_heading_chan);

/**
 * @brief Pack a heading into subscriber data.
 *
 * @param magnetic_heading Magnetic heading, which must fit in 24 bits.
 * @param calib_status Calibration status.
 * @return Subscriber data.
 */
static inline void *ecompass_heading_pack(CompassHeading magnetic_heading, uint8_t calib_status) {
  return (void *)(((uintptr_t)(uint32_t)magnetic_heading & 0xFFFFFFU) |
                  ((uintptr_t)calib_status << 24));
}

/**
 * @brief Unpack a heading from subscriber data.
 *
 * @param data Subscriber data.
 * @param[out] calib_status Calibration status.
 * @return Magnetic heading.
 */
static inline CompassHeading ecompass_heading_unpack(void *data, uint8_t *calib_status) {
  const uint32_t v = (uint32_t)(uintptr_t)data;
  *calib_status = (uint8_t)(v >> 24);
  const int32_t heading = (int32_t)(v & 0xFFFFFFU);
  return (heading & 0x800000) ? (heading - 0x1000000) : heading;
}

/** @brief Initialize the compass. */
extern void ecompass_service_init(void);

/**
 * @brief Handle a battery state change.
 *
 * Plugging the charger invalidates the calibration; unplugging it restarts calibration.
 *
 * @param new_state New battery state.
 */
extern void ecompass_handle_battery_state_change_event(PreciseBatteryChargeState new_state);

/** @brief Result of feeding a sample to the hard iron calibration. */
typedef enum {
  /** No new correction estimate available. */
  MagCalStatusNoSolution,
  /** Several fits close to the saved correction were found. */
  MagCalStatusSavedSampleMatch,
  /** A new correction estimate is available. */
  MagCalStatusNewSolutionAvail,
  /** Several fits close to one another were found; the correction is their average. */
  MagCalStatusNewLockedSolutionAvail
} MagCalStatus;

/**
 * @brief Feed a raw magnetometer sample to the hard iron calibration.
 *
 * Selects well-spread points among the samples and fits a sphere to them; its origin is the hard
 * iron correction.
 *
 * @param sample Raw sample, 3 axes.
 * @param saved_corr Previously saved correction, 3 axes, or NULL if none.
 * @param[out] new_corr Correction found, 3 axes; valid unless @ref MagCalStatusNoSolution is
 *                      returned.
 * @return Calibration status.
 */
extern MagCalStatus ecomp_corr_add_raw_mag_sample(int16_t *sample, int16_t *saved_corr,
                                                  int16_t *new_corr);

/**
 * @brief Drop the samples collected by ecomp_corr_add_raw_mag_sample() and reset its state.
 */
extern void ecomp_corr_reset(void);

/**
 * @brief Set whether the device is worn the other way up, inverting X and Y.
 *
 * @param rotated true if rotated by 180 degrees.
 */
void ecompass_set_rotated(bool rotated);

/**
 * @brief Check whether a task is subscribed to the compass.
 *
 * @param task Task.
 * @return true if subscribed.
 */
bool ecompass_task_subscribed(PebbleTask task);

/**
 * @brief Get the last published heading.
 *
 * @param[out] data Heading and calibration status.
 */
void ecompass_get_last_heading(CompassHeadingData *data);

/** @} */
