/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>

#include <pbl/analytics/analytics.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/malloc.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bitops.h>

#include <pebble/services/notifications/notification_storage.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/services/vibes/vibe_intensity.h>

PBL_LOG_MODULE_DECLARE(service_notifications, CONFIG_SERVICE_NOTIFICATIONS_LOG_LEVEL);

static void prv_notification_migration_iterator_callback(TimelineItem *notification,
                                                         SerializedTimelineItemHeader *header,
                                                         void *data) {
  header->common.timestamp -= *((int *)data);
  notification->header.timestamp = header->common.timestamp;
}

OBSERVERS_DEFINE(notification_observers);

// Last changes, indexed by sequence number, for observers to copy. Sequence numbers fit in the
// data of a notification next to the kind of change.
#define NUM_EVENTS     8
#define EVENT_SEQ_MASK 0x3fffffff

static struct {
  uint32_t seq;
  PebbleSysNotificationEvent event;
} s_events[NUM_EVENTS];
static uint32_t s_event_seq;

static void prv_release_action_result(PebbleSysNotificationActionResult *action_result) {
  if (!action_result) {
    return;
  }
  pbl_irq_lock();
  const bool last = (--action_result->refs == 0);
  pbl_irq_unlock();
  if (last) {
    pbl_free(action_result);
  }
}

static void prv_notify(const PebbleSysNotificationEvent *event) {
  PebbleSysNotificationActionResult *replaced = nullptr;

  pbl_irq_lock();
  // Sequence numbers start at 1, as 0 is the initial value of unused slots
  s_event_seq = (s_event_seq & EVENT_SEQ_MASK) + 1;
  const uint32_t seq = s_event_seq;
  if ((s_events[seq % NUM_EVENTS].seq != 0) &&
      (s_events[seq % NUM_EVENTS].event.type == NotificationActionResult)) {
    replaced = s_events[seq % NUM_EVENTS].event.action_result;
  }
  s_events[seq % NUM_EVENTS].seq = seq;
  s_events[seq % NUM_EVENTS].event = *event;
  pbl_irq_unlock();

  prv_release_action_result(replaced);

  observers_notify(&notification_observers, (void *)(((uintptr_t)seq << 2) | event->type));
}

bool notifications_get_event(void *data, PebbleSysNotificationEvent *event) {
  const uint32_t seq = ((uintptr_t)data >> 2) & EVENT_SEQ_MASK;
  bool found;
  pbl_irq_lock();
  found = (s_events[seq % NUM_EVENTS].seq == seq);
  if (found) {
    *event = s_events[seq % NUM_EVENTS].event;
    if ((event->type == NotificationActionResult) && event->action_result) {
      event->action_result->refs++;
    }
  }
  pbl_irq_unlock();
  if (!found) {
    PBL_LOG_WRN("Notification change %" PRIu32 " no longer kept", seq);
  }
  return found;
}

void notifications_put_event(PebbleSysNotificationEvent *event) {
  if (event->type == NotificationActionResult) {
    prv_release_action_result(event->action_result);
  }
}

void notifications_handle_notification_action_result(
    PebbleSysNotificationActionResult *action_result) {
  if (action_result) {
    // The reference of the kept change
    action_result->refs = 1;
  }
  prv_notify(&(PebbleSysNotificationEvent){
    .type = NotificationActionResult,
    .action_result = action_result,
  });
}

void notifications_handle_notification_removed(Uuid *notification_id) {
  prv_notify(&(PebbleSysNotificationEvent){
    .type = NotificationRemoved,
    .notification_id = *notification_id,
  });
}

void notifications_handle_notification_added(Uuid *notification_id) {
  prv_notify(&(PebbleSysNotificationEvent){
    .type = NotificationAdded,
    .notification_id = *notification_id,
  });
  PBL_ANALYTICS_ADD(notification_received_count, 1);
}

void notifications_handle_notification_acted_upon(Uuid *notification_id) {
  prv_notify(&(PebbleSysNotificationEvent){
    .type = NotificationActedUpon,
    .notification_id = *notification_id,
  });
}

void notifications_migrate_timezone(const int tz_diff) {
  notification_storage_rewrite(prv_notification_migration_iterator_callback, (void *)&tz_diff);
}

void notification_storage_init(void);
void vibe_intensity_init(void);

void notifications_init(void) {
  notification_storage_init();
}

void notifications_add_notification(TimelineItem *notification) {
  notification_storage_store(notification);

  notifications_handle_notification_added(&notification->header.id);
}
