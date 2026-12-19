/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup Foundation
//! @{

//! @addtogroup EventService
//! @{

//! @addtogroup CompassService
//!
//!     \brief The Compass Service combines information from Pebble's accelerometer and
//!     magnetometer to automatically calibrate
//!     the compass and transform the raw magnetic field information into a \ref CompassHeading,
//!     that is an angle to north. It also
//!     provides magnetic north and information about its status and accuracy through the \ref
//!     CompassHeadingData structure. The API is designed to also provide true north in a future
//!     release.
//!
//!     Note that not all platforms have compasses. To check for the presence of a compass at
//!     compile time for the current platform use the `PBL_COMPASS` define.
//!
//!     To learn more about the Compass Service and how to use it, read the
//!     <a href="https://developer.getpebble.com/guides/pebble-apps/sensors/magnetometer/">
//!     Determining Direction</a> guide.
//!
//!     For available code samples, see the
//!     <a href="https://github.com/pebble-examples/feature-compass">feature-compass</a> example.
//!
//! @{

/** @brief Enum describing the current state of the Compass Service */
typedef enum {
  /** The Compass Service is unavailable. */
  CompassStatusUnavailable = -1,
  /**
   * Compass is calibrating: data is invalid and should not be used
   * Data will become valid once calibration is complete
   */
  CompassStatusDataInvalid = 0,
  /** Compass is calibrating: the data is valid but the calibration is still being refined */
  CompassStatusCalibrating,
  /** Compass data is valid and the calibration has completed */
  CompassStatusCalibrated
} CompassStatus;

/**
 * @brief Represents an angle relative to get to a reference direction, e.g. (magnetic) north.
 *
 * The angle value is scaled linearly, such that a value of TRIG_MAX_ANGLE
 * corresponds to 360 degrees or 2 PI radians.
 * Thus, if heading towards north, north is 0, west is TRIG_MAX_ANGLE/4,
 * south is TRIG_MAX_ANGLE/2, and so on.
 */
typedef int32_t CompassHeading;

/** @brief Structure containing a single heading towards magnetic and true north. */
typedef struct {
  /**
   * Measured angle that increases counter-clockwise from magnetic north
   * (use `int clockwise_heading = TRIG_MAX_ANGLE - heading_data.magnetic_heading;`
   * for example to find your heading clockwise from magnetic north).
   */
  CompassHeading magnetic_heading;
  /** Currently same value as magnetic_heading (reserved for future implementation). */
  CompassHeading true_heading;
  /** Indicates the current state of the Compass Service calibration. */
  CompassStatus compass_status;
  /** Currently always false (reserved for future implementation). */
  bool is_declination_valid;
} CompassHeadingData;

//! Callback type for compass heading events
//! @param heading copy of last recorded heading
typedef void (*CompassHeadingHandler)(CompassHeadingData heading);

//! Set the minimum angular change required to generate new compass heading events.
//! The angular distance is measured relative to the last delivered heading event.
//! Use 0 to be notified of all movements.
//! Negative values and values > TRIG_MAX_ANGLE / 2 are not valid.
//! The default value of this property is TRIG_MAX_ANGLE / 360.
//! @return 0, success.
//! @return Non-Zero, if filter is invalid.
//! @see compass_service_subscribe
int compass_service_set_heading_filter(CompassHeading filter);

//! Subscribe to the compass heading event service. Once subscribed, the handler
//! gets called every time the angular distance relative to the previous value
//! exceeds the configured filter.
//! @param handler A callback to be executed on heading events
//! @see compass_service_set_heading_filter
//! @see compass_service_unsubscribe
void compass_service_subscribe(CompassHeadingHandler handler);

//! Unsubscribe from the compass heading event service. Once unsubscribed,
//! the previously registered handler will no longer be called.
//! @see compass_service_subscribe
void compass_service_unsubscribe(void);

//! Peek at the last recorded reading.
//! @param[out] data a pointer to a pre-allocated CompassHeadingData
//! @return Always returns 0 to indicate success.
int compass_service_peek(CompassHeadingData *data);

//! @} // group CompassService

//! @} // group EventService

//! @} // group Foundation
