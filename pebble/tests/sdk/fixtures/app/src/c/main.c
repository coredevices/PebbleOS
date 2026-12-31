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

// Exercise both measurement and drawing from the app's unprivileged stack.
static void prv_draw(Layer *layer, GContext *ctx) {
  const GRect bounds = layer_get_bounds(layer);
  GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  const char *text = "Hello 525! Привет";
  GSize size = graphics_text_layout_get_content_size(text, font, bounds, GTextOverflowModeWordWrap,
                                                     GTextAlignmentCenter);
  graphics_draw_text(ctx, text, font, bounds, GTextOverflowModeWordWrap, GTextAlignmentCenter,
                     NULL);
  APP_LOG(APP_LOG_LEVEL_INFO, "Drew text %d x %d", size.w, size.h);
}

int main(void) {
  s_now = time(NULL);
  localtime(&s_now);
  s_window = window_create();
  layer_set_update_proc(window_get_root_layer(s_window), prv_draw);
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
