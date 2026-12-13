/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/event_service_client.h>
#include <pebble/graphics/ui/clock.h>
#include <pebble/services/clock.h>
#include <pebble/syscall/syscall.h>

static_assert(sizeof(EventServiceInfo) == sizeof(GraphicsClockSubscription),
              "A clock subscription is an event service subscription");

static void prv_tick_handler(PebbleEvent *e, void *context) {
  GraphicsClockSubscription *subscription = context;
  struct pbl_tm local_time;
  const time_t tick_time = e->clock_tick.tick_time;
  sys_localtime_r(&tick_time, &local_time);
  graphics_clock_tick(subscription, (local_time.tm_hour * 60) + local_time.tm_min);
}

void graphics_clock_subscribe(GraphicsClockSubscription *subscription) {
  EventServiceInfo *info = (EventServiceInfo *)subscription->storage;
  *info = (EventServiceInfo){
    .type = PEBBLE_TICK_EVENT,
    .handler = prv_tick_handler,
    .context = subscription,
  };
  event_service_client_subscribe(info);
}

void graphics_clock_unsubscribe(GraphicsClockSubscription *subscription) {
  event_service_client_unsubscribe((EventServiceInfo *)subscription->storage);
}

void graphics_clock_copy_time_string(char *buffer, size_t size) {
  clock_copy_time_string(buffer, size);
}
