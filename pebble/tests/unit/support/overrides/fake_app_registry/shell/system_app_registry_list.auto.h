/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "system_app_ids.auto.h"

#include <pebble/process_management/app_install_manager.h>
#include <resource/resource_ids.auto.h>

extern const PebbleProcessMd *tictoc_get_app_info(void);
extern const PebbleProcessMd *music_app_get_info(void);
extern const PebbleProcessMd *notifications_app_get_info(void);
extern const PebbleProcessMd *alarms_app_get_info(void);
extern const PebbleProcessMd *watchfaces_get_app_info(void);
extern const PebbleProcessMd *settings_get_app_info(void);
extern const PebbleProcessMd *quiet_time_toggle_get_app_info(void);
extern const PebbleProcessMd *workout_app_get_info(void);
extern const PebbleProcessMd *on_communication_app_get_info(void);

static const AppRegistryEntry APP_RECORDS[] = {

  // System Apps
  {
    .id = APP_ID_TICTOC,
    .type = AppInstallStorageFw,
    .md_fn = &tictoc_get_app_info,
    .color.argb = GColorClearARGB8,
  },
  {.id = APP_ID_SETTINGS, .type = AppInstallStorageFw, .md_fn = &settings_get_app_info},
  {.id = APP_ID_MUSIC, .type = AppInstallStorageFw, .md_fn = &music_app_get_info},
  {.id = APP_ID_NOTIFICATIONS, .type = AppInstallStorageFw, .md_fn = &notifications_app_get_info},
  {.id = APP_ID_ALARMS, .type = AppInstallStorageFw, .md_fn = &alarms_app_get_info},
  {.id = APP_ID_WATCHFACES, .type = AppInstallStorageFw, .md_fn = &watchfaces_get_app_info},
  {.id = APP_ID_QUIET_TIME_TOGGLE,
   .type = AppInstallStorageFw,
   .md_fn = &quiet_time_toggle_get_app_info},
  {.id = APP_ID_WORKOUT, .type = AppInstallStorageFw, .md_fn = &workout_app_get_info},
  {.id = APP_ID_ON_COMMUNICATION,
   .type = AppInstallStorageFw,
   .md_fn = &on_communication_app_get_info},
};
