/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/wire/wire.h>

#include <pebble/apps/system/timeline/timeline.h>
#include <pebble/apps/system_app_ids.h>
#include <pebble/core/event_loop.h>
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

void shell_event_loop_init(void) {
  shell_prefs_init();
  notification_window_service_init();
  pbl_wire_subscribe(&s_notification_subscriber);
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
    default:
      break; // don't care
  }
}
