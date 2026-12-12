/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/fs/pfs.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/time.h>

#include <pebble/applib/event_service_client.h>
#include <pebble/core/events.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/services/app_cache.h>
#include <pebble/services/app_glances/app_glance_service.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/endpoint_private.h>
#include <pebble/services/clock.h>
#include <pebble/services/data_logging/data_logging_service.h>
#include <pebble/services/mic_capture.h>
#include <pebble/services/mic_manager.h>
#include <pebble/services/mic_stream.h>
#include <pebble/services/music_internal.h>
#include <pebble/services/notifications/alerts_private.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/persist.h>
#include <pebble/services/phone_call.h>
#include <pebble/services/process_management/app_order_storage.h>
#include <pebble/services/protobuf_log/protobuf_log.h>
#include <pebble/services/runlevel_impl.h>
#include <pebble/services/send_text_service.h>
#ifdef CONFIG_SERVICE_BLOB_DB
#include <pbl/services/chat/chat_service.h>
#endif
#include <pebble/services/services_normal.h>
#include <pebble/services/speaker/speaker_service.h>
#include <pebble/services/stationary.h>
#include <pebble/services/timeline/event.h>
#include <pebble/services/wakeup.h>
#ifdef CONFIG_SERVICE_WEATHER
#include <pebble/services/weather/weather_service.h>
#endif
#include <pebble/process_management/app_install_manager.h> // FIXME: This should really be in services/

#ifdef CONFIG_ORIENTATION_MANAGER
#include <pebble/services/orientation_manager.h>
#endif

#include <pbl/util/size.h>

#include <pebble/services/activity/activity.h>
#include <pebble/services/voice/voice.h>

// Minimum valid time: January 1, 2020 00:00:00 UTC (timestamp: 1577836800)
// This represents the minimum time we consider valid for activity initialization
#define MIN_VALID_TIME_TIMESTAMP 1577836800

// State for deferred activity initialization
static bool s_activity_init_deferred = false;
static EventServiceInfo s_time_event_info;

static void prv_time_set_event_handler(PebbleEvent *e, void *context) {
  // Check if time is now valid and activity init was deferred
  if (s_activity_init_deferred && pbl_realtime() >= MIN_VALID_TIME_TIMESTAMP) {
    // Time is now valid, initialize activity
    s_activity_init_deferred = false;

    // Unsubscribe from time events
    event_service_client_unsubscribe(&s_time_event_info);

    activity_init();
    // If the user had tracking enabled before init was deferred, start tracking now so we
    // don't miss steps when initialization happens after boot.
    if (activity_prefs_tracking_is_enabled()) {
      // Ensure the runlevel-enabled flag is set for the activity service so the usual
      // enable/disable machinery will attempt to start tracking. This covers the case
      // where services_set_runlevel() already ran before activity was initialized.
      activity_set_enabled(true);
      activity_start_tracking(false /* test_mode */);
    }
  }
}

static bool prv_is_time_valid_for_activity_init(void) {
  return pbl_realtime() >= MIN_VALID_TIME_TIMESTAMP;
}

void services_normal_early_init(void) {
  static struct pbl_fs_mount s_pfs_mount = {.mnt_point = "/", .ops = &pbl_fs_pfs_ops};
  int ret = pbl_fs_mount(&s_pfs_mount);
  PBL_ASSERTN(ret == 0);
}

void services_normal_init(void) {
  clock_init_prev_dst();

  persist_service_init();

  app_install_manager_init();

  blob_db_init_dbs();
  app_cache_init();
  phone_call_service_init();
  music_init();
  alarm_init();
  timeline_event_init();
  dls_init();

  wakeup_init();

  app_order_storage_init();

  // Check if time is valid before initializing activity
  if (prv_is_time_valid_for_activity_init()) {
    activity_init();
  } else {
    // Defer activity initialization until time is set properly
    s_activity_init_deferred = true;

    // Subscribe to time set events
    s_time_event_info = (EventServiceInfo){
      .type = PEBBLE_SET_TIME_EVENT,
      .handler = prv_time_set_event_handler,
    };
    event_service_client_subscribe(&s_time_event_info);
  }

  notifications_init();
  alerts_init();
  send_text_service_init();
#ifdef CONFIG_SERVICE_BLOB_DB
  chat_service_init();
#endif
  protobuf_log_init();

#ifdef CONFIG_SERVICE_WEATHER
  weather_service_init();
#endif

  speaker_service_init();

#ifdef CONFIG_SERVICE_MIC_MANAGER
  mic_manager_init();
#endif
#ifdef CONFIG_SERVICE_MIC_STREAM
  mic_stream_service_init();
#endif
#ifdef CONFIG_SERVICE_MIC_CAPTURE
  mic_capture_service_init();
#endif
#ifdef CONFIG_MIC
  voice_init();
#endif

  app_glance_service_init();
}

static struct ServiceRunLevelSetting s_runlevel_settings[] = {
  {
    .set_enable_fn = wakeup_enable,
    .enable_mask = R_Stationary | R_Normal,
  },
  {
    .set_enable_fn = alarm_service_enable_alarms,
    .enable_mask = R_LowPower | R_Stationary | R_Normal,
  },
  {
    .set_enable_fn = activity_set_enabled,
    .enable_mask = R_Stationary | R_Normal,
  },
  {
    .set_enable_fn = stationary_run_level_enable,
    .enable_mask = R_Stationary | R_Normal,
  },
  {
    .set_enable_fn = dls_set_send_enable_run_level,
    .enable_mask = R_Normal,
  },
  {
    .set_enable_fn = blob_db_enabled,
    .enable_mask = R_Normal,
  },
#ifdef CONFIG_ORIENTATION_MANAGER
  {
    .set_enable_fn = orientation_manager_enable,
    // FirmwareUpdate would otherwise call enable(false) and un-rotate the
    // display, so the progress UI looks inverted in Left-Handed Mode.
    .enable_mask = R_LowPower | R_Stationary | R_FirmwareUpdate | R_Normal,
  }
#endif
};

void services_normal_set_runlevel(RunLevel runlevel) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_runlevel_settings); ++i) {
    struct ServiceRunLevelSetting *service = &s_runlevel_settings[i];
    service->set_enable_fn(((1 << runlevel) & service->enable_mask) != 0);
  }
}
