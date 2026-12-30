/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/time.h>
#include <pbl/wire/wire.h>

#include <pebble/graphics/ui/clock.h>
#include <pebble/services/clock.h>
#include <pebble/services/tick_timer.h>
#include <pebble/syscalls.h>

static_assert(sizeof(struct pbl_wire_subscriber) <= sizeof(GraphicsClockSubscription),
              "A clock subscription holds a tick subscriber");

static void prv_tick_handler(void *data, void *context) {
  GraphicsClockSubscription *subscription = context;
  struct pbl_tm local_time;
  // Ticks hold the low 32 bits of the time
  const time_t tick_time = pbl_time_from_low32((uint32_t)(uintptr_t)data, sys_get_time());
  sys_localtime_r(&tick_time, &local_time);
  graphics_clock_tick(subscription, (local_time.tm_hour * 60) + local_time.tm_min);
}

void graphics_clock_subscribe(GraphicsClockSubscription *subscription) {
  struct pbl_wire_subscriber *subscriber = (struct pbl_wire_subscriber *)subscription->storage;
  *subscriber = (struct pbl_wire_subscriber){
    .chan = &tick_timer_chan,
    .fn = prv_tick_handler,
    .context = subscription,
  };
  pbl_wire_subscribe(subscriber);
}

void graphics_clock_unsubscribe(GraphicsClockSubscription *subscription) {
  pbl_wire_unsubscribe((struct pbl_wire_subscriber *)subscription->storage);
}

void graphics_clock_copy_time_string(char *buffer, size_t size) {
  clock_copy_time_string_timestamp(buffer, size, sys_get_time());
}
