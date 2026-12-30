/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SENSOR_MAG
#error "Use pebble/apps/common/applib/compass_service.c instead if we don't have a magnetometer"
#endif

//! @file compass_service_stub.c
//!
//! Implements the compass_service for devices that don't actually have a compass. See
//! pebble/apps/common/applib/compass_service.c for the real implementation for boards that do have
//! a compass.

#include <pebble/applib/compass_service.h>
#include <pebble/process_management/process_manager.h>

//! @return which status value we should use to indicate we have no compass
static CompassStatus prv_get_status(void) {
  if (process_manager_compiled_with_legacy2_sdk() || process_manager_compiled_with_legacy3_sdk()) {
    // This value is new in 4.x. Use the old CompassStatusDataInvalid value instead for old apps
    // that may not know how to handle the previously undefined status.
    return CompassStatusDataInvalid;
  }

  return CompassStatusUnavailable;
}

int compass_service_peek(CompassHeadingData *data) {
  *data = (CompassHeadingData){.compass_status = prv_get_status()};

  return 0;
}

int compass_service_set_heading_filter(CompassHeading filter) {
  // Just ignore the filter, we're not going to call the handler regularly anyway.
  return 0;
}

void compass_service_subscribe(CompassHeadingHandler handler) {
  CompassHeadingData data = {.compass_status = prv_get_status()};

  // Call the handler once to indicate status
  handler(data);
}

void compass_service_unsubscribe(void) {
  // Nothing to do because we never handle the subscribe in the first place
}
