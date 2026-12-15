/* SPDX-FileCopyrightText: 2026 Eyal Leifenberg */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/notification_service.h>
#include <pebble/applib/notification_service_private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/services/notifications/notifications.h>
#include <pebble/syscall/syscall.h>

static NotificationServiceState *prv_get_state(void) {
  return app_state_get_notification_service_state();
}

[[maybe_unused]] static void prv_handle_notification_event(void *data, void *context) {
  NotificationServiceState *state = context;
  const PebbleSysNotificationType type = notifications_get_event_type(data);
  if ((type != NotificationAdded) && (type != NotificationRemoved) &&
      (type != NotificationActedUpon)) {
    return;
  }

  if (state->handler) {
    state->handler(notification_service_peek_count());
  }
}

void notification_service_subscribe(NotificationCountHandler handler) {
  NotificationServiceState *state = prv_get_state();
  state->handler = handler;
#ifdef CONFIG_SERVICE_NOTIFICATIONS
  pbl_wire_subscribe(&state->subscriber);
#endif
}

void notification_service_unsubscribe(void) {
  NotificationServiceState *state = prv_get_state();
#ifdef CONFIG_SERVICE_NOTIFICATIONS
  pbl_wire_unsubscribe(&state->subscriber);
#endif
  state->handler = nullptr;
}

uint16_t notification_service_peek_count(void) {
#ifdef CONFIG_SERVICE_NOTIFICATIONS
  return sys_notification_service_get_count();
#else
  return 0;
#endif
}

void notification_service_state_init(NotificationServiceState *state) {
  *state = (NotificationServiceState){};
#ifdef CONFIG_SERVICE_NOTIFICATIONS
  state->subscriber = (struct pbl_wire_subscriber){
    .chan = &notification_chan,
    .fn = prv_handle_notification_event,
    .context = state,
  };
#endif
}
