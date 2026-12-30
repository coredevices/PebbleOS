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
// And in a section the linker script does not name.
const char *g_other __attribute__((section(".names"))) = "three";
// What nothing defines is null wherever the app is loaded.
extern void fixture_absent(void) __attribute__((weak));
// Nor is a pointer to it in the data anything but null.
void (*g_hook)(void) __attribute__((section(".names"))) = fixture_absent;

static void prv_tick(struct tm *tick_time, TimeUnits units_changed) {
  g_count++;
}

int main(void) {
  s_now = time(NULL);
  localtime(&s_now);
  s_window = window_create();
  window_stack_push(s_window, g_count == 3);
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick);
  app_log(APP_LOG_LEVEL_INFO, g_names[0], g_count, g_names[1], g_other);
  if (fixture_absent) {
    fixture_absent();
  }
  if (g_hook) {
    g_hook();
  }
  app_event_loop();
  window_destroy(s_window);
}
