/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/apps/system/timeline/timeline.h>
#include <pebble/apps/system_app_ids.h>
#include <pebble/core/events.h>
#include <pebble/popups/mic_banner.h>
#include <pebble/popups/notifications/notification_window.h>
#include <pebble/popups/timeline/peek.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/app_inbox_service.h>
#include <pebble/services/app_outbox_service.h>
#include <pebble/services/compositor/compositor.h>
#include <pebble/shell/prefs.h>
#include <pebble/shell/prefs_private.h>
#include <pebble/shell/sdk/watchface.h>
#include <pebble/shell/shell_event_loop.h>

void shell_event_loop_init(void) {
  shell_prefs_init();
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
}

void shell_event_loop_handle_event(PebbleEvent *e) {
  switch (e->type) {
    case PEBBLE_APP_FETCH_REQUEST_EVENT:
      app_manager_handle_app_fetch_request_event(&e->app_fetch_request);
      return;

    case PEBBLE_SYS_NOTIFICATION_EVENT:
      notification_window_handle_notification(&e->sys_notification);
      return;

    case PEBBLE_REMINDER_EVENT:
      // This handles incoming Reminders
      notification_window_handle_reminder(&e->reminder);
      return;

    default:
      break; // don't care
  }
}
