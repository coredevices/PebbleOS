/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble.h>

// Enums are short in every ABI, as the structures of the firmware have them.
_Static_assert(sizeof(TimeUnits) == 1, "enums are not short");

static Window *s_window;
static time_t s_now;
// In the data, and pointers in the data to what is in the code. Not static, or the compiler
// reads them when it compiles.
int g_count = 3;
const char *g_names[] = {"one", "two"};

static void prv_tick(struct tm *tick_time, TimeUnits units_changed) {
  g_count++;
}

int main(void) {
  s_now = time(NULL);
  localtime(&s_now);
  s_window = window_create();
  window_stack_push(s_window, g_count == 3);
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick);
  app_log(APP_LOG_LEVEL_INFO, g_names[0], g_count, g_names[1]);
  app_event_loop();
  window_destroy(s_window);
}
