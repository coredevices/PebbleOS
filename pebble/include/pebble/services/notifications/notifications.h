/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/kernel/time.h>
#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/timeline/item.h>

/**
 * @defgroup services_notifications Notifications
 * @ingroup services
 * @brief Notification storage, alerting policy and Do Not Disturb.
 *
 * A notification is a TimelineItem of type TimelineItemTypeNotification (see
 * @ref services_timeline_item). Notifications arrive from the phone through the Notifs BlobDB, from
 * ANCS on iOS (@ref services_notifications_ancs) or are created on the watch. They are kept in a
 * flash file (@ref services_notifications_notification_storage) that is wiped at boot, and every
 * change is notified to @ref notification_chan.
 *
 * Whether and how the user is alerted is decided by the alerts service
 * (@ref services_notifications_alerts), which combines the user preferences
 * (@ref services_notifications_alerts_preferences) with the Do Not Disturb state
 * (@ref services_notifications_do_not_disturb).
 *
 * Posting a notification created on the watch:
 *
 * @code{.c}
 * AttributeList attr_list = {};
 * attribute_list_add_cstring(&attr_list, AttributeIdTitle, "Title");
 * attribute_list_add_cstring(&attr_list, AttributeIdBody, "Body text");
 *
 * AttributeList dismiss_attrs = {};
 * attribute_list_add_cstring(&dismiss_attrs, AttributeIdTitle, "Dismiss");
 * TimelineItemActionGroup action_group = {
 *   .num_actions = 1,
 *   .actions = (TimelineItemAction[]){
 *     {.id = 0, .type = TimelineItemActionTypeDismiss, .attr_list = dismiss_attrs},
 *   },
 * };
 *
 * TimelineItem *item = timeline_item_create_with_attributes(
 *     pbl_realtime(), 0, TimelineItemTypeNotification, LayoutIdNotification, &attr_list,
 *     &action_group);
 * attribute_list_destroy_list(&attr_list);
 * attribute_list_destroy_list(&dismiss_attrs);
 * if (item) {
 *   notifications_add_notification(item);
 *   timeline_item_destroy(item);
 * }
 * @endcode
 *
 * Removing it again:
 *
 * @code{.c}
 * notification_storage_remove(&id);
 * notifications_handle_notification_removed(&id);
 * @endcode
 * @{
 */

/** @brief Outcome of an action invoked on a timeline item. */
typedef enum {
  /** The action succeeded. */
  ActionResultTypeSuccess,
  /** The action failed. */
  ActionResultTypeFailure,
  /** The phone needs the user to pick a follow-up action from the result's action group. */
  ActionResultTypeChaining,
  /** The phone asks the watch to start a reply. */
  ActionResultTypeDoResponse,
  /** The action succeeded and the ANCS notification should also be dismissed. */
  ActionResultTypeSuccessANCSDismiss,
} ActionResultType;

/**
 * @brief Result of an action, notified to @ref notification_chan.
 *
 * Allocated on the kernel heap as a single block with the attributes and actions following the
 * struct. The notifications service frees it once its last reference is released.
 */
typedef struct {
  /** Id of the item the action was invoked on. */
  Uuid id;
  /** Outcome of the action. */
  ActionResultType type;
  /** Result attributes, typically a message (title) and a large icon. */
  AttributeList attr_list;
  /** Follow-up actions, used with ActionResultTypeChaining. */
  TimelineItemActionGroup action_group;
  /** @cond INTERNAL_HIDDEN */
  uint8_t refs;
  /** @endcond */
} PebbleSysNotificationActionResult;

/** @brief Kind of change of notifications. */
typedef enum {
  /** A notification was added. */
  NotificationAdded,
  /** A notification was acted upon or updated on the phone. */
  NotificationActedUpon,
  /** A notification was removed. */
  NotificationRemoved,
  /** An action returned its result. */
  NotificationActionResult
} PebbleSysNotificationType;

/** @brief Change of notifications. */
typedef struct {
  /** Kind of change. */
  PebbleSysNotificationType type;
  /**
   * Changes are no longer kept: any notification may have changed, and the notification or the
   * result of this change is not set.
   */
  bool lost;
  union {
    /** Notification, for every kind but @ref NotificationActionResult. */
    Uuid notification_id;
    /** Result, possibly NULL, for @ref NotificationActionResult. */
    PebbleSysNotificationActionResult *action_result;
  };
} PebbleSysNotificationEvent;

/**
 * @brief Notified when notifications change.
 *
 * The data identifies the change. Its kind is read with notifications_get_event_type(), and the
 * change itself with notifications_get_event().
 */
PBL_WIRE_CHANNEL_DECLARE(notification_chan);

/**
 * @brief Get the kind of a change notified to @ref notification_chan.
 *
 * Works from any task, including unprivileged apps.
 *
 * @param data Data of the notification.
 * @return Kind of change.
 */
static inline PebbleSysNotificationType notifications_get_event_type(void *data) {
  return (PebbleSysNotificationType)((uintptr_t)data & 0x3);
}

/**
 * @brief Get a change notified to @ref notification_chan.
 *
 * The last changes are kept, so a subscriber running late may find its change gone. It is then
 * told once that changes were lost, see @ref PebbleSysNotificationEvent.lost, to read again what
 * it keeps of the notifications, and gets nothing for the other changes that were made before
 * that. An action result that is gone is always got, without its result.
 *
 * The action result of a change, if any, stays valid until notifications_put_event() is called.
 *
 * @param data Data of the notification.
 * @param[out] event Copy of the change.
 * @return true if @p event was set, false if there is nothing to handle.
 */
bool notifications_get_event(void *data, PebbleSysNotificationEvent *event);

/**
 * @brief Release a change got with notifications_get_event().
 *
 * @param event Change.
 */
void notifications_put_event(PebbleSysNotificationEvent *event);

/**
 * @brief Initialize the notifications service.
 *
 * Initializes notification storage, which discards all stored notifications.
 */
void notifications_init(void);

/**
 * @brief Post the result of an invoked action.
 *
 * @param action_result Result allocated on the kernel heap, or NULL when there is no result to
 *                      show. Ownership passes to the notifications service.
 */
void notifications_handle_notification_action_result(
    PebbleSysNotificationActionResult *action_result);

/**
 * @brief Announce that a notification was added to storage.
 *
 * @param notification_id Id of the added notification. It is copied.
 */
void notifications_handle_notification_added(Uuid *notification_id);

/**
 * @brief Announce that a stored notification was acted upon or updated on the phone.
 *
 * @param notification_id Id of the notification. It is copied.
 */
void notifications_handle_notification_acted_upon(Uuid *notification_id);

/**
 * @brief Announce that a notification was removed.
 *
 * Only notifies; remove the notification from storage with notification_storage_remove().
 *
 * @param notification_id Id of the removed notification. It is copied.
 */
void notifications_handle_notification_removed(Uuid *notification_id);

/**
 * @brief Store a notification and announce it to the system.
 *
 * The item is serialized into storage, so the caller keeps ownership of @p notification.
 *
 * @param notification Notification to add.
 */
void notifications_add_notification(TimelineItem *notification);

/** @} */
