/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/time.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/core/events.h>
#include <pebble/graphics/ui/app_window_stack.h>
#include <pebble/graphics/ui/window_stack.h>
#include <pebble/process_state/app_state/app_state.h>
#include <trigger_alarm.h>

typedef struct {
  Window window;
} TriggerAlarmData;

static void handle_init(void) {
  TriggerAlarmData *data = app_malloc_check(sizeof(TriggerAlarmData));

  app_state_set_user_data(data);
  window_init(&data->window, WINDOW_NAME("Trigger Alarm Demo"));
  const bool animated = true;
  app_window_stack_push(&data->window, animated);

  PebbleEvent e = (PebbleEvent){
    .type = PEBBLE_ALARM_CLOCK_EVENT,
    .alarm_clock = {.alarm_time = pbl_realtime(), .alarm_label = "Wake Up"}
  };

  event_put(&e);
}

static void handle_deinit(void) {
  TriggerAlarmData *data = (TriggerAlarmData *)app_state_get_user_data();
  app_free(data);
}

static void s_main(void) {
  handle_init();

  app_event_loop();

  handle_deinit();
}

const PebbleProcessMd *trigger_alarm_get_app_info() {
  static const PebbleProcessMdSystem s_trigger_alarm = {
    .common.main_func = s_main,
    .name = "Trigger Alarm"
  };

  return (const PebbleProcessMd *)&s_trigger_alarm;
}
