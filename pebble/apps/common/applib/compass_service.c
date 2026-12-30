/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifndef CONFIG_SENSOR_MAG
#error \
    "Use pebble/apps/common/applib/compass_service_stub.c instead if we don't have a magnetometer"
#endif

#include <pbl/kernel/fatal.h>
#include <pbl/util/trig.h>
#include <pbl/wire/wire.h>

#include <pebble/applib/app_timer.h>
#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/compass_service.h>
#include <pebble/applib/compass_service_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/system_applib_state.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <pebble/services/ecompass.h>
#include <pebble/syscalls.h>

#define PEEK_TIMEOUT_MS 11 * 1000

static CompassServiceConfig **prv_get_config(PebbleTask task) {
  CompassServiceConfig **config = nullptr;

  if (task == PebbleTask_Unknown) {
    task = pebble_task_get_current();
  }

  if (task == PebbleTask_App) {
    config = app_state_get_compass_config();
  } else if (task == PebbleTask_Worker) {
    config = worker_state_get_compass_config();
  } else if (task == PebbleTask_Main) {
    config = system_applib_get_compass_config();
  } else {
    pbl_panic();
  }

  if (*config == nullptr) {
    // Note that config will never be NULL after grabbing it from an app,
    // worker, or kernel state.  However, the value pointed to it may be
    // NULL.
    *config = applib_zalloc(sizeof(CompassServiceConfig));
  }

  return config;
}

static void prv_do_data_handle(void *heading, void *context) {
  uint8_t calib_status;
  const CompassHeading magnetic_heading = ecompass_heading_unpack(heading, &calib_status);

  CompassHeadingData data = {
    .is_declination_valid = false,
    .compass_status = calib_status,
    .magnetic_heading = magnetic_heading,
    .true_heading = magnetic_heading
  };

  CompassServiceConfig *config = *prv_get_config(PebbleTask_Unknown);
  if (config->compass_cb != nullptr) {
    if (PBL_ABS(config->last_angle - data.magnetic_heading) > config->compass_filter) {
      config->compass_cb(data);
      config->last_angle = data.magnetic_heading;
    }
  }
}

// Callback for disabling compass service on timeout
static void prv_peek_timeout_callback(void *data) {
  compass_service_unsubscribe();
}

int compass_service_peek(CompassHeadingData *data) {
  CompassServiceConfig *config = *prv_get_config(PebbleTask_Unknown);
  if ((config->peek_timer == nullptr) && !sys_ecompass_service_subscribed()) {
    // If we haven't initialized the compass yet by subscribing, do that now.
    compass_service_subscribe(nullptr);
  }

  sys_ecompass_get_last_heading(data);

  if (data->is_declination_valid) {
    data->true_heading += config->heading_declination;
  }

  // 11 second timer to turn off compass, reset timeout every peek
  if (config->peek_timer == nullptr) {
    config->peek_timer = app_timer_register(PEEK_TIMEOUT_MS, prv_peek_timeout_callback, nullptr);
  } else {
    app_timer_reschedule(config->peek_timer, PEEK_TIMEOUT_MS);
  }

  return (0);
}

int compass_service_set_heading_filter(CompassHeading filter) {
  if ((filter < 0) || (filter > (TRIG_MAX_ANGLE / 2))) {
    return (-1);
  }

  CompassServiceConfig *config = *prv_get_config(PebbleTask_Unknown);
  config->compass_filter = filter;
  return (0);
}

void compass_service_subscribe(CompassHeadingHandler handler) {
  CompassServiceConfig *config = *prv_get_config(PebbleTask_Unknown);

  // Subscribing again replaces the subscription
  pbl_wire_unsubscribe(&config->subscriber);
  *config = (const CompassServiceConfig){};
  config->compass_cb = handler;

  config->subscriber = (struct pbl_wire_subscriber){
    .chan = &ecompass_heading_chan,
    .fn = prv_do_data_handle,
  };

  pbl_wire_subscribe(&config->subscriber);
}

void compass_service_unsubscribe(void) {
  CompassServiceConfig **config = prv_get_config(PebbleTask_Unknown);
  pbl_wire_unsubscribe(&(*config)->subscriber);
  applib_free(*config);
  *config = nullptr;
}
