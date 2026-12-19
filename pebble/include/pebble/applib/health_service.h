/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>
#include <time.h>

#include <pebble/api/health_service.h>
#include <pebble/services/hrm/hrm_manager.h>
#include <pebble/services/light_level.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup EventService
//!   @{
//!     @addtogroup HealthService
//!
//! \brief Get access to health information like step count, sleep totals, etc.
//!
//! The HealthService provides your app access to the step count and sleep activity of the user.
//!
//! @{

// Docs are duplicated in both branches so that the SDK generator picks them up.
#if defined(PBL_HEALTH)

//! Convenience macro to switch between two expressions depending on health support.
//! On platforms with health support the first expression will be chosen, the second otherwise.
#define PBL_IF_HEALTH_ELSE(if_true, if_false) (if_true)

#else

//! Convenience macro to switch between two expressions depending on health support.
//! On platforms with health support the first expression will be chosen, the second otherwise.
#define PBL_IF_HEALTH_ELSE(if_true, if_false) (if_false)
#endif

// -------------------------------------------------------------------------------------------------
// The following types are internally used to implement the cache for the health service.
// They are declared here and not in health_service_private.h to avoid a cyclic dependency between
// health_events.h and their declaration.

//! @internal
// Auxiliary data passed into HealthEventHandler along with the health event type.
typedef struct {
  uint32_t steps; //!< Total number of steps for today
} HealthEventMovementUpdateData;

//! @internal
typedef struct {
  uint32_t total_seconds;         //!< Total number of seconds of sleep for today
  uint32_t total_restful_seconds; //!< Total number of restful seconds
} HealthEventSleepUpdateData;

//! @internal
typedef struct {
  uint16_t day_id; //!< The new day_id for today
} HealthEventSignificantUpdateData;

//! @internal
typedef struct {
  uint8_t current_bpm;
  uint8_t resting_bpm;
  bool off_wrist;
  bool is_filtered;
  uint8_t confidence; //!< algorithm confidence, 0-100
} HealthEventHeartRateUpdateData;

//! @internal
typedef struct {
  uint16_t ppi_ms;
  uint8_t confidence; //!< algorithm confidence, 0-100
} HealthEventHRVUpdateData;

//! @internal
typedef struct {
  union {
    HealthEventMovementUpdateData movement_update;
    HealthEventSleepUpdateData sleep_update;
    HealthEventSignificantUpdateData significant_update;
    HealthEventHeartRateUpdateData heart_rate_update;
    HealthEventHRVUpdateData hrv_update;
  };
} HealthEventData;

//!     @} // end addtogroup HealthService
//!   @} // end addtogroup EventService
//! @} // end addtogroup Foundation
