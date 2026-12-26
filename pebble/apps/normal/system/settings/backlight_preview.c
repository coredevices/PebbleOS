/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "backlight_preview.h"

#ifdef CONFIG_BACKLIGHT_HAS_COLOR

#include "backlight_color.h"

#include <stdio.h>
#include <string.h>

#include <pbl/i18n/i18n.h>
#include <pbl/util/math.h>
#include <pbl/util/trig.h>
#include <pbl/util/units.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/services/clock.h>
#include <pebble/services/light.h>
#include <pebble/services/light_circadian.h>
#include <pebble/shell/prefs.h>
#include <pebble/ui/ui.h>

#define FRAME_MS 100
//! Minutes of the day passing each frame while it runs
#define FRAME_MINUTES  10
#define STEP_MINUTES   30
#define STEP_REPEAT_MS 150
#define ARC_HEIGHT     56
#define SUN_RADIUS     6
#define LINE_HEIGHT    22

typedef struct {
  Window window;
  AppTimer *timer;
  BacklightSunTimes sun;
  uint16_t minute;
  bool paused;
  char time_buffer[TIME_STRING_REQUIRED_LENGTH];
  char from_buffer[48];
  char to_buffer[48];
  char color_buffer[48];
  char phase_buffer[48];
} PreviewData;

//! Minutes from solar noon to an anchor that follows it
static int prv_after_noon(const BacklightSunTimes *sun, BacklightAnchor anchor) {
  return light_minutes_between(sun->minute[BacklightAnchor_Noon], sun->minute[anchor]);
}

//! Height of the sun over the horizon in trig units: a half cosine for the day, another for the
//! night
static int32_t prv_sun_height(const BacklightSunTimes *sun, int from_noon) {
  const int day_half = prv_after_noon(sun, BacklightAnchor_Sunset);
  const int away = PBL_ABS(from_noon);
  if (day_half > 0 && away <= day_half) {
    return cos_lookup(TRIG_MAX_ANGLE / 4 * away / day_half);
  }
  const int half = PBL_MIN_PER_DAY / 2;
  return -cos_lookup(TRIG_MAX_ANGLE / 4 * (half - away) / (half - day_half));
}

static const char *prv_phase(const BacklightSunTimes *sun, int minute) {
  const int from_noon = light_minutes_offset(sun->minute[BacklightAnchor_Noon], minute);
  const int away = PBL_ABS(from_noon);
  if (away <= prv_after_noon(sun, BacklightAnchor_Sunset)) {
    return (from_noon < 0) ? pbl_i18n_noop("Morning") : pbl_i18n_noop("Afternoon");
  }
  if (away <= prv_after_noon(sun, BacklightAnchor_Dusk)) {
    return (from_noon < 0) ? pbl_i18n_noop("Dawn") : pbl_i18n_noop("Dusk");
  }
  return pbl_i18n_noop("Night");
}

//! A keyframe by its sun point and time, or its time alone when it is a set one
static void prv_format_keyframe(PreviewData *data, char *buffer, size_t size, const char *prefix,
                                uint8_t index) {
  const BacklightCircadian *config = backlight_get_circadian();
  const BacklightAnchor anchor = config->keyframes[index].anchor;
  char time[TIME_STRING_REQUIRED_LENGTH];
  backlight_format_minute(time, sizeof(time),
                          light_circadian_keyframe_minute(config, &data->sun, index));
  if (anchor == BacklightAnchor_Time) {
    snprintf(buffer, size, "%s %s", (const char *)pbl_i18n_get(prefix, data), time);
  } else {
    snprintf(buffer, size, "%s %s %s", (const char *)pbl_i18n_get(prefix, data),
             (const char *)pbl_i18n_get(backlight_anchor_label(anchor), data), time);
  }
}

//! Lights the current time's color and describes what it is made of
static void prv_show(PreviewData *data) {
  const BacklightCircadian *config = backlight_get_circadian();
  const BacklightBlend blend = light_circadian_blend(config, &data->sun, data->minute);
  light_set_color_rgb888(blend.color);

  backlight_format_minute(data->time_buffer, sizeof(data->time_buffer), data->minute);
  snprintf(data->phase_buffer, sizeof(data->phase_buffer), "%s",
           (const char *)pbl_i18n_get(prv_phase(&data->sun, data->minute), data));
  const size_t length = strlen(data->phase_buffer);
  if (blend.brightness < 100) {
    snprintf(data->phase_buffer + length, sizeof(data->phase_buffer) - length, ", %d%% %s",
             blend.brightness, (const char *)pbl_i18n_get("Bright", data));
  }
  prv_format_keyframe(data, data->from_buffer, sizeof(data->from_buffer), pbl_i18n_noop("From"),
                      blend.from);
  prv_format_keyframe(data, data->to_buffer, sizeof(data->to_buffer), pbl_i18n_noop("To"),
                      blend.to);
  const uint32_t from = config->keyframes[blend.from].color;
  const uint32_t to = config->keyframes[blend.to].color;
  if (from == to) {
    snprintf(data->color_buffer, sizeof(data->color_buffer), "%s",
             (const char *)pbl_i18n_get(backlight_color_label(from), data));
  } else {
    snprintf(data->color_buffer, sizeof(data->color_buffer), "%d%% %s %s", blend.percent,
             (const char *)pbl_i18n_get("to", data),
             (const char *)pbl_i18n_get(backlight_color_label(to), data));
  }
  layer_mark_dirty(&data->window.layer);
}

static void prv_draw_text(GContext *ctx, const char *text, const char *font, int y, int width) {
  graphics_draw_text(ctx, text, fonts_get_system_font(font), GRect(0, y, width, LINE_HEIGHT + 8),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, nullptr);
}

//! The sun's path across a day centered on solar noon, with the sun where it is now
static void prv_draw_sun(GContext *ctx, const PreviewData *data, int top, int width) {
  const int horizon = top + ARC_HEIGHT / 2;
  const int reach = ARC_HEIGHT / 2 - SUN_RADIUS;
  graphics_context_set_stroke_color(ctx, GColorDarkGray);
  graphics_draw_line(ctx, GPoint(0, horizon), GPoint(width, horizon));

  GPoint previous = GPointZero;
  for (int x = 0; x <= width; x += 4) {
    const int from_noon = x * PBL_MIN_PER_DAY / width - PBL_MIN_PER_DAY / 2;
    const GPoint point =
        GPoint(x, horizon - prv_sun_height(&data->sun, from_noon) * reach / TRIG_MAX_RATIO);
    if (x > 0) {
      graphics_draw_line(ctx, previous, point);
    }
    previous = point;
  }

  const int from_noon = light_minutes_offset(data->sun.minute[BacklightAnchor_Noon], data->minute);
  const int32_t height = prv_sun_height(&data->sun, from_noon);
  const GPoint sun = GPoint((from_noon + PBL_MIN_PER_DAY / 2) * width / PBL_MIN_PER_DAY,
                            horizon - height * reach / TRIG_MAX_RATIO);
  graphics_context_set_fill_color(ctx, (height >= 0) ? GColorOrange : GColorDarkGray);
  graphics_fill_circle(ctx, sun, SUN_RADIUS);
}

static void prv_update_proc(Layer *layer, GContext *ctx) {
  PreviewData *data = window_get_user_data((Window *)layer);
  const int width = layer->bounds.size.w;
  int y = (layer->bounds.size.h - (LINE_HEIGHT * 5 + 8 + ARC_HEIGHT)) / 2;

  // A window with its own update proc has to paint its background itself
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, &layer->bounds);
  graphics_context_set_text_color(ctx, GColorBlack);
  prv_draw_text(ctx, data->time_buffer, FONT_KEY_GOTHIC_28_BOLD, y, width);
  y += LINE_HEIGHT + 8;
  prv_draw_sun(ctx, data, y, width);
  if (!light_has_location()) {
    // Under the horizon at noon, where the sun's path never goes
    prv_draw_text(ctx, (const char *)pbl_i18n_get("No Location", data), FONT_KEY_GOTHIC_14,
                  y + ARC_HEIGHT / 2, width);
  }
  y += ARC_HEIGHT;
  prv_draw_text(ctx, data->phase_buffer, FONT_KEY_GOTHIC_18_BOLD, y, width);
  y += LINE_HEIGHT;
  prv_draw_text(ctx, data->from_buffer, FONT_KEY_GOTHIC_18, y, width);
  y += LINE_HEIGHT;
  prv_draw_text(ctx, data->to_buffer, FONT_KEY_GOTHIC_18, y, width);
  y += LINE_HEIGHT;
  prv_draw_text(ctx, data->color_buffer, FONT_KEY_GOTHIC_18_BOLD, y, width);
}

static void prv_tick(void *context) {
  PreviewData *data = context;
  if (!data->paused) {
    data->minute = light_minute_of_day(data->minute + FRAME_MINUTES);
    prv_show(data);
  }
  data->timer = app_timer_register(FRAME_MS, prv_tick, data);
}

static void prv_step(PreviewData *data, int minutes) {
  data->paused = true;
  data->minute = light_minute_of_day(data->minute + minutes);
  prv_show(data);
}

static void prv_up_click(ClickRecognizerRef recognizer, void *context) {
  prv_step(context, -STEP_MINUTES);
}

static void prv_down_click(ClickRecognizerRef recognizer, void *context) {
  prv_step(context, STEP_MINUTES);
}

static void prv_select_click(ClickRecognizerRef recognizer, void *context) {
  PreviewData *data = context;
  data->paused = !data->paused;
}

static void prv_click_config(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, STEP_REPEAT_MS, prv_up_click);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, STEP_REPEAT_MS, prv_down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click);
}

static void prv_window_load(Window *window) {
  PreviewData *data = window_get_user_data(window);
  layer_set_update_proc(&window->layer, prv_update_proc);
  // Held on: the colors are the point of this screen
  light_enable(true);
  prv_show(data);
  data->timer = app_timer_register(FRAME_MS, prv_tick, data);
}

static void prv_window_unload(Window *window) {
  PreviewData *data = window_get_user_data(window);
  app_timer_cancel(data->timer);
  light_set_system_color();
  light_enable(false);
  window_deinit(window);
  pbl_i18n_free_all(data);
  app_free(data);
}

void backlight_preview_push(void) {
  PreviewData *data = app_malloc_check(sizeof(*data));
  struct pbl_tm now;
  clock_get_time_tm(&now);
  *data = (PreviewData){
    .sun = light_get_sun_times(),
    .minute = now.tm_hour * PBL_MIN_PER_HOUR + now.tm_min,
  };

  window_init(&data->window, WINDOW_NAME("Backlight Preview"));
  window_set_user_data(&data->window, data);
  window_set_window_handlers(&data->window, &(WindowHandlers){
                                              .load = prv_window_load,
                                              .unload = prv_window_unload,
                                            });
  window_set_click_config_provider_with_context(&data->window, prv_click_config, data);
  app_window_stack_push(&data->window, true /* animated */);
}

#endif // CONFIG_BACKLIGHT_HAS_COLOR
