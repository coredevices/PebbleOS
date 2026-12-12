/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file services.c
//!
//! This file should control the initialization of the various services in the right order.
//! I'll slowly move initialization routines into here as we continue to refactor services.
//! For now this will just be woefully incomplete.

#include <pbl/bluetooth/prf_store.h>
#include <pbl/cron/cron.h>
#include <pbl/util/size.h>

#include <pebble/mfg/mfg_info.h>
#include <pebble/services/accel_manager.h>
#include <pebble/services/app_session.h>
#include <pebble/services/bluetooth/bluetooth_ctl.h>
#include <pebble/services/bluetooth/bonding.h>
#include <pebble/services/firmware_update.h>
#include <pebble/services/hrm/hrm_manager.h>
#include <pebble/services/light.h>
#include <pebble/services/poll_remote.h>
#include <pebble/services/put_bytes/put_bytes.h>
#include <pebble/services/remote_input.h>
#include <pebble/services/runlevel_impl.h>
#include <pebble/services/services_common.h>
#include <pebble/services/touch/touch.h>
#include <pebble/services/vibe_pattern.h>

void services_common_init(void) {
  firmware_update_init();
  put_bytes_init();
  poll_remote_init();
  accel_manager_init();
  light_init();

  pbl_cron_init();

  pbl_bt_prf_store_init();
  bt_bonding_init();

#ifdef CONFIG_APP_INSTALL
  app_session_capabilities_init();
#endif

  remote_input_init();

  bt_ctl_init();

#ifdef CONFIG_SERVICE_TOUCH
  // Gate on the same symbol that compiles touch.c and its consumers (e.g. the remote input
  // endpoint), so no configuration can reach the touch service before touch_init() has run.
  touch_init();
#endif

#ifdef CONFIG_SERVICE_HRM
  hrm_manager_init();
#endif
}

static struct ServiceRunLevelSetting s_runlevel_settings[] = {
  {
    .set_enable_fn = accel_manager_enable,
    .enable_mask = R_Stationary | R_FirmwareUpdate | R_Normal,
  },
  {
    .set_enable_fn = light_allow,
    .enable_mask = R_LowPower | R_FirmwareUpdate | R_Normal,
  },
  {.set_enable_fn = vibe_service_set_enabled,
   .enable_mask = R_LowPower | R_FirmwareUpdate | R_Normal},
  {
    .set_enable_fn = bt_ctl_set_enabled,
    .enable_mask = R_FirmwareUpdate | R_Normal,
  },
#ifdef CONFIG_SERVICE_HRM
  {
    .set_enable_fn = hrm_manager_enable,
    .enable_mask = R_Normal,
  },
#endif
};

void services_common_set_runlevel(RunLevel runlevel) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_runlevel_settings); ++i) {
    struct ServiceRunLevelSetting *service = &s_runlevel_settings[i];
    service->set_enable_fn(((1 << runlevel) & service->enable_mask) != 0);
  }
}
