/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dark_mode_updater.h"

#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/util/time.h>
#include <pbl/wire/wire.h>

#include <pebble/apps/system/timeline/timeline.h>
#include <pebble/apps/system_app_ids.h>
#include <pebble/core/comm_session.h>
#include <pebble/core/event_loop.h>
#include <pebble/popups/alarm_popup.h>
#include <pebble/popups/bluetooth_pairing_ui.h>
#include <pebble/popups/mic_banner.h>
#include <pebble/popups/notifications/notification_window.h>
#include <pebble/popups/timeline/peek.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/workout_service.h>
#include <pebble/services/alarms/alarm.h>
#include <pebble/services/app_inbox_service.h>
#include <pebble/services/app_outbox_service.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/services/imaging.h>
#include <pebble/services/music.h>
#include <pebble/services/music_endpoint.h>
#include <pebble/services/notifications/do_not_disturb.h>
#include <pebble/services/stationary.h>
#include <pebble/services/timeline/calendar.h>
#include <pebble/services/timeline/event.h>
#include <pebble/services/timeline/peek.h>
#include <pebble/shell/normal/app_idle_timeout.h>
#include <pebble/shell/normal/battery_ui.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/prefs_private.h>
#include <pebble/shell/shell_event_loop.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/modals/modal_manager.h>

// Force-compact every growable settings DB on first boot after upgrade.
// Pre-growable-files devices keep their original full-size settings file allocation forever
// otherwise, which on devices with many installed apps shows up as launcher scroll lag.
static void prv_settings_dbs_compaction_migration_cb(void *data) {
  blob_db_compact_growable_dbs();
  shell_prefs_set_settings_dbs_compacted_v1(true);
}

static void prv_maybe_run_settings_dbs_compaction_migration(void) {
  if (shell_prefs_get_settings_dbs_compacted_v1()) {
    return;
  }
  pbl_sys_work_call(prv_settings_dbs_compaction_migration_cb, nullptr);
}

static void prv_battery_state_changed(void *data, void *context) {
  if (!launcher_popups_are_blocked()) {
    battery_ui_handle_state_change_event(battery_get_precise_charge_state());
  }
}

static struct pbl_wire_subscriber s_battery_state_subscriber = {
  .chan = &battery_state_chan,
  .fn = prv_battery_state_changed,
};

static void prv_notification_changed(void *data, void *context) {
  if (launcher_popups_are_blocked()) {
    return;
  }
  PebbleSysNotificationEvent event;
  if (!notifications_get_event(data, &event)) {
    return;
  }
  // This handles incoming Notifications and actions on Notifications and Reminders
  notification_window_handle_notification(&event);
  notifications_put_event(&event);
}

static struct pbl_wire_subscriber s_notification_subscriber = {
  .chan = &notification_chan,
  .fn = prv_notification_changed,
};

static void prv_alarm_went_off(void *data, void *context) {
  if (!launcher_popups_are_blocked()) {
    stationary_wake_up();
    // Alarms hold the low 32 bits of the time
    alarm_popup_push_window(pbl_time_from_low32((uint32_t)(uintptr_t)data, pbl_realtime()));
  }
}

static struct pbl_wire_subscriber s_alarm_subscriber = {
  .chan = &alarm_chan,
  .fn = prv_alarm_went_off,
};

static void prv_calendar_changed(void *data, void *context) {
  do_not_disturb_handle_calendar_change();
}

static struct pbl_wire_subscriber s_calendar_subscriber = {
  .chan = &calendar_chan,
  .fn = prv_calendar_changed,
};

static void prv_blob_db_changed(void *data, void *context) {
  struct blob_db_change change;
  if (!blob_db_get_change(data, &change)) {
    return;
  }
  if (change.lost) {
    timeline_event_handle_blobdb_event();
    prefs_private_handle_blob_db_lost();
    return;
  }
  // Calendar should only handle pin_db events
  if (change.event.db_id == BlobDBIdPins) {
    timeline_event_handle_blobdb_event();
  } else if (change.event.db_id == BlobDBIdPrefs) {
    prefs_private_handle_blob_db_event(&change.event);
  }
}

static struct pbl_wire_subscriber s_blob_db_subscriber = {
  .chan = &blob_db_chan,
  .fn = prv_blob_db_changed,
};

static void prv_timeline_peek_changed(void *data, void *context) {
  timeline_peek_handle_peek_changed();
}

static struct pbl_wire_subscriber s_timeline_peek_subscriber = {
  .chan = &timeline_peek_chan,
  .fn = prv_timeline_peek_changed,
};

static void prv_workout_changed(void *data, void *context) {
  // If a workout is ongoing, keep the app at the top of the launcher.
  // When a workout is stopped it will return to it's normal position after the
  // default timeout.
  // Derive the pin from the workout state rather than the event type: closing the app while
  // the workout keeps running must not downgrade the pin to an expiring one.
  app_install_mark_prioritized(APP_ID_WORKOUT, !workout_service_is_workout_ongoing());
}

static struct pbl_wire_subscriber s_workout_subscriber = {
  .chan = &workout_chan,
  .fn = prv_workout_changed,
};

static void prv_dnd_changed(void *data, void *context) {
  notification_window_handle_dnd_event((bool)(uintptr_t)data);
}

static struct pbl_wire_subscriber s_dnd_subscriber = {
  .chan = &do_not_disturb_chan,
  .fn = prv_dnd_changed,
};

static void prv_comm_session_changed(void *data, void *context) {
  const PebbleCommSessionEvent event = comm_session_event_unpack(data);
  music_endpoint_handle_mobile_app_event(&event);
  imaging_handle_comm_session_event(&event);
}

static struct pbl_wire_subscriber s_comm_session_subscriber = {
  .chan = &comm_session_chan,
  .fn = prv_comm_session_changed,
};

// Told once the mobile app answers the phone version request
static void prv_remote_app_info_changed(void *data, void *context) {
  music_endpoint_handle_mobile_app_info_event((enum pbl_pp_remote_os)(uintptr_t)data);
}

static struct pbl_wire_subscriber s_remote_app_info_subscriber = {
  .chan = &remote_app_info_chan,
  .fn = prv_remote_app_info_changed,
};

static void prv_dark_mode_changed(void *data, void *context) {
  // Modal UI resolves the theme colors while drawing
  modal_manager_mark_dirty();
}

static struct pbl_wire_subscriber s_dark_mode_subscriber = {
  .chan = &dark_mode_chan,
  .fn = prv_dark_mode_changed,
};

static void prv_music_changed(void *data, void *context) {
  if ((music_event_type(data) == PebbleMediaEventTypePlaybackStateChanged) &&
      (music_event_value(data) == MusicPlayStatePlaying)) {
    app_install_mark_prioritized(APP_ID_MUSIC, true /* can_expire */);
  }
}

static struct pbl_wire_subscriber s_music_subscriber = {
  .chan = &music_chan,
  .fn = prv_music_changed,
};

static void prv_app_will_focus(void *data, void *context) {
  if ((bool)(uintptr_t)data) {
    app_idle_timeout_resume();
  } else {
    app_idle_timeout_pause();
  }
}

static struct pbl_wire_subscriber s_app_will_focus_subscriber = {
  .chan = &app_will_focus_chan,
  .fn = prv_app_will_focus,
};

void shell_event_loop_init(void) {
  shell_prefs_init();
  pbl_wire_subscribe(&s_app_will_focus_subscriber);
  pbl_wire_subscribe(&s_battery_state_subscriber);
  pbl_wire_subscribe(&s_alarm_subscriber);
  pbl_wire_subscribe(&s_notification_subscriber);
  pbl_wire_subscribe(&s_calendar_subscriber);
  pbl_wire_subscribe(&s_timeline_peek_subscriber);
  pbl_wire_subscribe(&s_blob_db_subscriber);
  pbl_wire_subscribe(&s_workout_subscriber);
  pbl_wire_subscribe(&s_dnd_subscriber);
  pbl_wire_subscribe(&s_comm_session_subscriber);
  pbl_wire_subscribe(&s_remote_app_info_subscriber);
  bluetooth_pairing_ui_init();
  pbl_wire_subscribe(&s_dark_mode_subscriber);
  pbl_wire_subscribe(&s_music_subscriber);
  dark_mode_updater_init();
  prv_maybe_run_settings_dbs_compaction_migration();
  notification_window_service_init();
  app_inbox_service_init();
  app_outbox_service_init();
  app_message_sender_init();
  watchface_init();
  timeline_peek_init();
  mic_banner_init();
  // Start activity tracking if enabled
  if (activity_prefs_tracking_is_enabled()) {
    activity_start_tracking(false /*test_mode*/);
  }
  workout_service_init();
}
