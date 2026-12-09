/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "status_bar_layer.h"

#include <pbl/kernel/assert.h>
#include <pbl/util/math.h>
#include <pbl/util/string.h>

#include <applib/app_logging.h>
#include <applib/applib_malloc.auto.h>
#include <applib/fonts/fonts.h>
#include <applib/graphics/framebuffer.h>
#include <applib/graphics/graphics.h>
#include <applib/graphics/graphics_line.h>
#include <applib/graphics/text.h>
#include <applib/graphics/utf8.h>
#include <applib/ui/window_stack.h>
#include <kernel/ui/kernel_ui.h>
#include <pebble/services/clock.h>
#include <process_state/app_state/app_state.h>
#include <shell/system_theme.h>
#include <syscall/syscall.h>

typedef struct StatusBarTextFormat {
  GTextOverflowMode overflow_mode;
  GTextAlignment text_alignment;
  GFont font;
} StatusBarTextFormat;

//! Font and bar size of a mode. The large sizes center the time vertically in a taller bar.
typedef enum StatusBarClockSize {
  StatusBarClockSizeDefault,
  StatusBarClockSizeLargeBold,
  StatusBarClockSizeExtraLargeBold,
  StatusBarClockSizeHuge,
} StatusBarClockSize;

// Outlined modes share the size of their plain mode; they only add an outline around the glyphs.
static PBL_ALWAYS_INLINE StatusBarClockSize prv_clock_size(StatusBarLayerMode mode) {
  switch (mode) {
    case StatusBarLayerModeClockLargeBold:
    case StatusBarLayerModeClockLargeBoldOutlined:
      return StatusBarClockSizeLargeBold;
    case StatusBarLayerModeClockExtraLargeBold:
    case StatusBarLayerModeClockExtraLargeBoldOutlined:
      return StatusBarClockSizeExtraLargeBold;
    case StatusBarLayerModeClockHuge:
    case StatusBarLayerModeClockHugeOutlined:
      return StatusBarClockSizeHuge;
    default:
      return StatusBarClockSizeDefault;
  }
}

static PBL_ALWAYS_INLINE bool prv_mode_is_outlined(StatusBarLayerMode mode) {
  return mode == StatusBarLayerModeClockLargeBoldOutlined ||
         mode == StatusBarLayerModeClockExtraLargeBoldOutlined ||
         mode == StatusBarLayerModeClockHugeOutlined;
}

// Big & Bold or larger: centered vertically in a taller bar, and kept clear of the info text.
static PBL_ALWAYS_INLINE bool prv_mode_has_large_clock(StatusBarLayerMode mode) {
  return prv_clock_size(mode) != StatusBarClockSizeDefault;
}

static PBL_ALWAYS_INLINE bool prv_mode_is_clock(StatusBarLayerMode mode) {
  return mode == StatusBarLayerModeClock || mode == StatusBarLayerModeClockBold ||
         prv_mode_has_large_clock(mode);
}

static PBL_ALWAYS_INLINE StatusBarTextFormat prv_get_text_format(const StatusBarLayerConfig *config,
                                                                 bool is_title) {
  const PlatformType platform = process_manager_current_platform();
  const StatusBarLayerMode mode = config ? config->mode : StatusBarLayerModeClock;
  StatusBarClockSize size = prv_clock_size(mode);
  // The "Huge" clock leaves no room for info text in its own font, so the info text uses the
  // "Big & Bold" font instead.
  if (!is_title && size == StatusBarClockSizeHuge) {
    size = StatusBarClockSizeLargeBold;
  }
  const char *font_key;
  switch (size) {
#if defined(CONFIG_RECOVERY_FW)
    // PRF ships no Gothic 36 Bold, so "Huge" uses the "Bigger & Bolder" fonts there.
    case StatusBarClockSizeHuge:
#else
    case StatusBarClockSizeHuge:
      font_key = PBL_PLATFORM_SWITCH(platform,
                                     /*aplite*/ FONT_KEY_GOTHIC_28_BOLD,
                                     /*basalt*/ FONT_KEY_GOTHIC_28_BOLD,
                                     /*chalk*/ FONT_KEY_GOTHIC_28_BOLD,
                                     /*diorite*/ FONT_KEY_GOTHIC_28_BOLD,
                                     /*emery*/ FONT_KEY_GOTHIC_36_BOLD,
                                     /*flint*/ FONT_KEY_GOTHIC_28_BOLD,
                                     /*gabbro*/ FONT_KEY_GOTHIC_36_BOLD);
      break;
#endif
    case StatusBarClockSizeExtraLargeBold:
      font_key = PBL_PLATFORM_SWITCH(platform,
                                     /*aplite*/ FONT_KEY_GOTHIC_24_BOLD,
                                     /*basalt*/ FONT_KEY_GOTHIC_24_BOLD,
                                     /*chalk*/ FONT_KEY_GOTHIC_24_BOLD,
                                     /*diorite*/ FONT_KEY_GOTHIC_24_BOLD,
                                     /*emery*/ FONT_KEY_GOTHIC_28_BOLD,
                                     /*flint*/ FONT_KEY_GOTHIC_24_BOLD,
                                     /*gabbro*/ FONT_KEY_GOTHIC_28_BOLD);
      break;
    case StatusBarClockSizeLargeBold:
      font_key = PBL_PLATFORM_SWITCH(platform,
                                     /*aplite*/ FONT_KEY_GOTHIC_18_BOLD,
                                     /*basalt*/ FONT_KEY_GOTHIC_18_BOLD,
                                     /*chalk*/ FONT_KEY_GOTHIC_18_BOLD,
                                     /*diorite*/ FONT_KEY_GOTHIC_18_BOLD,
                                     /*emery*/ FONT_KEY_GOTHIC_24_BOLD,
                                     /*flint*/ FONT_KEY_GOTHIC_18_BOLD,
                                     /*gabbro*/ FONT_KEY_GOTHIC_24_BOLD);
      break;
    case StatusBarClockSizeDefault: {
      const bool bold = (mode == StatusBarLayerModeClockBold);
      const char *gothic_14 = bold ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_14;
      const char *gothic_18 = bold ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_18;
      font_key = PBL_PLATFORM_SWITCH(platform,
                                     /*aplite*/ gothic_14,
                                     /*basalt*/ gothic_14,
                                     /*chalk*/ gothic_14,
                                     /*diorite*/ gothic_14,
                                     /*emery*/ gothic_18,
                                     /*flint*/ gothic_14,
                                     /*gabbro*/ gothic_18);
      break;
    }
  }
  return (StatusBarTextFormat){
    .overflow_mode = GTextOverflowModeTrailingEllipsis,
    .text_alignment = GTextAlignmentCenter,
    .font = fonts_get_system_font(font_key),
  };
}

static int prv_height_for_mode(StatusBarLayerMode mode) {
  const PlatformType platform = process_manager_current_platform();
  switch (prv_clock_size(mode)) {
    case StatusBarClockSizeHuge:
      return _STATUS_BAR_LAYER_HUGE_HEIGHT(platform);
    case StatusBarClockSizeExtraLargeBold:
      return _STATUS_BAR_LAYER_EXTRA_LARGE_BOLD_HEIGHT(platform);
    case StatusBarClockSizeLargeBold:
      return _STATUS_BAR_LAYER_LARGE_BOLD_HEIGHT(platform);
    case StatusBarClockSizeDefault:
      break;
  }
  return _STATUS_BAR_LAYER_HEIGHT(platform);
}

static int prv_height(const StatusBarLayerConfig *config) {
  return prv_height_for_mode(config ? config->mode : StatusBarLayerModeClock);
}

int16_t status_bar_layer_get_height_for_mode(StatusBarLayerMode mode) {
  return prv_height_for_mode(mode);
}

// Function prototypes
static void prv_status_bar_layer_update_clock(StatusBarLayer *status_bar_layer);
static void prv_tick_timer_handler_cb(PebbleEvent *e, void *cb_data);
static void prv_render(GContext *ctx, const GRect *bounds, StatusBarLayerConfig *config,
                       StatusBarLayer *status_bar_layer);
static void prv_marquee_stop(StatusBarLayer *status_bar_layer);

static void prv_set_mode(StatusBarLayer *status_bar_layer, StatusBarLayerMode mode) {
  if (!prv_mode_is_clock(status_bar_layer->config.mode)) {
    prv_marquee_stop(status_bar_layer);
  }
  status_bar_layer->config.mode = mode;
  if (prv_mode_is_clock(mode)) {
    status_bar_layer->previous_min_of_day = -1;
  } else {
    status_bar_layer->marquee = nullptr;
  }
}

static void prv_status_bar_property_changed(struct Layer *layer) {
  StatusBarLayer *status_bar_layer = (StatusBarLayer *)layer;
  const int16_t height = prv_height(&status_bar_layer->config);
  if (layer->frame.size.h != height) {
    layer->frame.size.h = height;
  }
  if (layer->bounds.size.h != height) {
    layer->bounds.size.h = height;
  }
}

static void prv_refresh_theme_colors(StatusBarLayer *status_bar_layer) {
  if (status_bar_layer->layer.follows_theme) {
    StatusBarLayerConfig *config = &status_bar_layer->config;
    config->foreground_color = system_theme_get_fg_color();
    if (!gcolor_is_transparent(config->background_color)) {
      config->background_color = system_theme_get_bg_color();
    }
  }
}

static void prv_status_bar_layer_render(Layer *layer, GContext *ctx) {
  StatusBarLayer *status_bar_layer = (StatusBarLayer *)layer;
  prv_refresh_theme_colors(status_bar_layer);
  // During a window transition with fixed status bars, ignore horizontal offset of the window.
  // For two windows with a status bar at (0,0), this will make sure that both status bars share the
  // same screen coordinates despite the window movement - the clip_box prevents overdrawing.
  // This is a first step towards a general purpose system for static status bars.

  const int16_t stored_drawing_box_x = ctx->draw_state.drawing_box.origin.x;
  if (window_stack_is_animating_with_fixed_status_bar(app_state_get_window_stack())) {
    ctx->draw_state.drawing_box.origin.x -= status_bar_layer->layer.window->layer.frame.origin.x;
  }

  prv_render(ctx, &status_bar_layer->layer.bounds, &status_bar_layer->config, status_bar_layer);

  ctx->draw_state.drawing_box.origin.x = stored_drawing_box_x;
}

void status_bar_layer_init(StatusBarLayer *status_bar_layer) {
  PBL_ASSERTN(status_bar_layer);
  *status_bar_layer = (StatusBarLayer){
    .previous_min_of_day = -1,
  };

  // The status bar needs to be as wide as the framebuffer we will render it into, which may be less
  // wide than the display e.g. if an app is running in bezel mode. The current graphics context's
  // contains the appropriate size.
  GContext *ctx = graphics_context_get_current_context();
  const GSize current_framebuffer_size = graphics_context_get_framebuffer_size(ctx);

  layer_init(&status_bar_layer->layer,
             &GRect(0, 0, current_framebuffer_size.w, prv_height(nullptr)));
  status_bar_layer->layer.update_proc = prv_status_bar_layer_render;
  status_bar_layer->layer.property_changed_proc = prv_status_bar_property_changed;

  // tick event to callback which checks every second if the time is correct
  status_bar_layer->tick_event = (EventServiceInfo){
    .type = PEBBLE_TICK_EVENT,
    .handler = prv_tick_timer_handler_cb,
    .context = status_bar_layer
  };
  event_service_client_subscribe(&(status_bar_layer->tick_event));

  // Third-party apps keep the documented white-on-black defaults. System UI follows the system
  // theme on color displays.
  status_bar_layer->config = (StatusBarLayerConfig){
    .foreground_color = GColorWhite,
    .background_color = GColorBlack,
    .separator.mode = StatusBarLayerSeparatorModeNone,
  };
  status_bar_layer->layer.follows_theme = PBL_IF_COLOR_ELSE(system_theme_is_system_ui(), false);
  prv_refresh_theme_colors(status_bar_layer);

  status_bar_layer->title_timer_id = nullptr;
}

StatusBarLayer *status_bar_layer_create(void) {
  StatusBarLayer *layer = applib_type_zalloc(StatusBarLayer);
  if (layer) {
    status_bar_layer_init(layer);
  }
  return layer;
}

void status_bar_layer_destroy(StatusBarLayer *status_bar_layer) {
  if (!status_bar_layer) {
    return;
  }
  status_bar_layer_deinit(status_bar_layer);
  applib_free(status_bar_layer);
}

void status_bar_layer_deinit(StatusBarLayer *status_bar_layer) {
  layer_deinit(&status_bar_layer->layer);
  if (!prv_mode_is_clock(status_bar_layer->config.mode)) {
    prv_marquee_stop(status_bar_layer);
  }
  if (status_bar_layer->title_timer_id != nullptr) {
    app_timer_cancel(status_bar_layer->title_timer_id);
  }
  event_service_client_unsubscribe(&(status_bar_layer->tick_event));
}

Layer *status_bar_layer_get_layer(StatusBarLayer *status_bar_layer) {
  PBL_ASSERTN(status_bar_layer);
  return &status_bar_layer->layer;
}

void status_bar_layer_set_colors(StatusBarLayer *status_bar_layer, GColor background,
                                 GColor foreground) {
  PBL_ASSERTN(status_bar_layer);

  status_bar_layer->layer.follows_theme = false;
  if (gcolor_equal(status_bar_layer->config.background_color, background) &&
      gcolor_equal(status_bar_layer->config.foreground_color, foreground)) {
    return;
  }

  status_bar_layer->config.background_color = background;
  status_bar_layer->config.foreground_color = foreground;
  layer_mark_dirty(&(status_bar_layer->layer));
}

void status_bar_layer_set_colors_follow_theme(StatusBarLayer *status_bar_layer,
                                              bool transparent_background) {
  PBL_ASSERTN(status_bar_layer);
  status_bar_layer->config.background_color =
      transparent_background ? GColorClear : system_theme_get_bg_color();
  status_bar_layer->layer.follows_theme = true;
  prv_refresh_theme_colors(status_bar_layer);
  layer_mark_dirty(&status_bar_layer->layer);
}

GColor status_bar_layer_get_background_color(const StatusBarLayer *status_bar_layer) {
  PBL_ASSERTN(status_bar_layer);
  return status_bar_layer->config.background_color;
}

GColor status_bar_layer_get_foreground_color(const StatusBarLayer *status_bar_layer) {
  PBL_ASSERTN(status_bar_layer);
  return status_bar_layer->config.foreground_color;
}

void status_bar_layer_set_title(StatusBarLayer *status_bar_layer, const char *text, bool revert,
                                bool animated) {
  // copies the contents at text into title_text_buffer for display, truncating on a codepoint
  // boundary so multi-byte titles stay valid UTF-8
  utf8_truncate_with_ellipsis(text, status_bar_layer->config.title_text_buffer,
                              TITLE_TEXT_BUFFER_SIZE);
  if (revert) { // revert title text back to clock time after STATUS_BAR_LAYER_TITLE_TIMEOUT
    if (status_bar_layer->title_timer_id != nullptr) {
      app_timer_cancel(status_bar_layer->title_timer_id);
    }
    status_bar_layer->title_timer_id = app_timer_register(
        STATUS_BAR_LAYER_TITLE_TIMEOUT, status_bar_layer_reset_title, status_bar_layer);
  }
  prv_set_mode(status_bar_layer, StatusBarLayerModeLoading);
  layer_mark_dirty(&(status_bar_layer->layer));
}

const char *status_bar_layer_get_title(const StatusBarLayer *status_bar_layer) {
  PBL_ASSERTN(status_bar_layer);
  return status_bar_layer->config.title_text_buffer;
}

void status_bar_layer_reset_title(void *cb_data) {
  StatusBarLayer *status_bar_layer = (StatusBarLayer *)cb_data;
  // set title text mode to 'clock', update text, and setup timer to allow clock text to update
  prv_set_mode(status_bar_layer, StatusBarLayerModeClock);
  prv_status_bar_layer_update_clock(status_bar_layer);
}

void status_bar_layer_set_info_text(StatusBarLayer *status_bar_layer, const char *text) {
  PBL_ASSERTN(status_bar_layer);
  strncpy(status_bar_layer->config.info_text_buffer, text, INFO_TEXT_BUFFER_SIZE);
  layer_mark_dirty(&(status_bar_layer->layer));
}

// Sets info text either ot X/Y or percentage if total is larger than MAX_INFO_TOTAL
void status_bar_layer_set_info_progress(StatusBarLayer *status_bar_layer, uint16_t current,
                                        uint16_t total) {
  PBL_ASSERTN(status_bar_layer);
  if (current > total) {
    // do not display
    return;
  } else {
    char *str = status_bar_layer->config.info_text_buffer;
    memset(str, 0, INFO_TEXT_BUFFER_SIZE);
    if (total > MAX_INFO_TOTAL) { // total is large; display as a percentage
      itoa_int(current * 100 / total, str, 10);
      strcat(str, "%");
    } else { // display as an X/Y
      itoa_int(current, str, 10);
      strcat(str, "/");
      char buffer[(INFO_TEXT_BUFFER_SIZE - 1) / 2];
      itoa_int(total, buffer, 10);
      strcat(str, buffer);
    }
  }
  layer_mark_dirty(&(status_bar_layer->layer));
}

const char *status_bar_layer_get_info_text(const StatusBarLayer *status_bar_layer) {
  PBL_ASSERTN(status_bar_layer);
  return status_bar_layer->config.info_text_buffer;
}

void status_bar_layer_reset_info(StatusBarLayer *status_bar_layer) {
  PBL_ASSERTN(status_bar_layer);
  memset(status_bar_layer->config.info_text_buffer, 0,
         sizeof(status_bar_layer->config.info_text_buffer));
  layer_mark_dirty(&status_bar_layer->layer);
}

void status_bar_layer_set_separator_mode(StatusBarLayer *status_bar_layer,
                                         StatusBarLayerSeparatorMode mode) {
  PBL_ASSERTN(status_bar_layer);
  status_bar_layer->config.separator.mode = mode;
  layer_mark_dirty(&(status_bar_layer->layer));
}

void status_bar_layer_set_mode(StatusBarLayer *status_bar_layer, StatusBarLayerMode mode) {
  PBL_ASSERTN(status_bar_layer);
  prv_set_mode(status_bar_layer, mode);
  GRect frame = status_bar_layer->layer.frame;
  frame.size.h = prv_height(&status_bar_layer->config);
  layer_set_frame(&status_bar_layer->layer, &frame);
  layer_mark_dirty(&status_bar_layer->layer);
}

void status_bar_layer_set_separator_load_percentage(StatusBarLayer *status_bar_layer,
                                                    int16_t percentage) {
  PBL_ASSERTN(status_bar_layer);
  // TODO: animation related function
  layer_mark_dirty(&(status_bar_layer->layer));
}

StatusBarLayerSeparatorMode status_bar_layer_get_separator_mode(
    const StatusBarLayer *status_bar_layer) {
  PBL_ASSERTN(status_bar_layer);
  return status_bar_layer->config.separator.mode;
}

//*****************************************************************************
//* INTERNAL FUNCTIONS
//*****************************************************************************

// Manual internal function to refresh title text clock and mark dirty
static void prv_status_bar_layer_update_clock(StatusBarLayer *status_bar_layer) {
  clock_copy_time_string(status_bar_layer->config.title_text_buffer,
                         sizeof(status_bar_layer->config.title_text_buffer));
  layer_mark_dirty(&(status_bar_layer->layer));
}

// Callback for updating title text clock's time
static void prv_tick_timer_handler_cb(PebbleEvent *e, void *cb_data) {
  StatusBarLayer *status_bar_layer = (StatusBarLayer *)cb_data;
  if (!prv_mode_is_clock(status_bar_layer->config.mode)) {
    return;
  }
  struct pbl_tm currtime;
  const time_t tick_time = e->clock_tick.tick_time;
  sys_localtime_r(&tick_time, &currtime);
  const int min_of_day = (currtime.tm_hour * 60) + currtime.tm_min;
  if (status_bar_layer->previous_min_of_day != min_of_day) {
    prv_status_bar_layer_update_clock(status_bar_layer); // update clock text and mark dirty
    status_bar_layer->previous_min_of_day = min_of_day;
  }
}

#define MARQUEE_TICK_MS          33
#define MARQUEE_MS_PER_PX        20
#define MARQUEE_REWIND_MS_PER_PX 2
#define MARQUEE_PAUSE_START_MS   600
#define MARQUEE_PAUSE_END_MS     750
#define MARQUEE_CYCLES           3
#define ROUND_TITLE_EDGE_MARGIN  2

typedef struct StatusBarMarquee {
  AppTimer *timer;
  uint32_t elapsed_ms;
  int16_t offset;
  int16_t span;
} StatusBarMarquee;

static void prv_marquee_stop(StatusBarLayer *status_bar_layer) {
  StatusBarMarquee *marquee = status_bar_layer->marquee;
  if (!marquee) {
    return;
  }
  if (marquee->timer) {
    app_timer_cancel(marquee->timer);
  }
  applib_free(marquee);
  status_bar_layer->marquee = nullptr;
}

static void prv_marquee_cb(void *context) {
  StatusBarLayer *status_bar_layer = context;
  StatusBarMarquee *marquee = status_bar_layer->marquee;
  marquee->timer = nullptr;

  const uint32_t span = marquee->span;
  const uint32_t fwd_ms = span * MARQUEE_MS_PER_PX;
  const uint32_t rewind_ms = span * MARQUEE_REWIND_MS_PER_PX;
  const uint32_t cycle_ms = MARQUEE_PAUSE_START_MS + fwd_ms + MARQUEE_PAUSE_END_MS + rewind_ms;
  if (marquee->elapsed_ms / cycle_ms >= MARQUEE_CYCLES) {
    marquee->offset = 0;
    layer_mark_dirty(&status_bar_layer->layer);
    return;
  }

  const uint32_t t = marquee->elapsed_ms % cycle_ms;
  int16_t offset;
  uint32_t sleep_ms;
  if (t < MARQUEE_PAUSE_START_MS) {
    offset = 0;
    sleep_ms = MARQUEE_PAUSE_START_MS - t;
  } else if (t < MARQUEE_PAUSE_START_MS + fwd_ms) {
    offset = (t - MARQUEE_PAUSE_START_MS) / MARQUEE_MS_PER_PX;
    sleep_ms = MARQUEE_TICK_MS;
  } else if (t < MARQUEE_PAUSE_START_MS + fwd_ms + MARQUEE_PAUSE_END_MS) {
    offset = span;
    sleep_ms = MARQUEE_PAUSE_START_MS + fwd_ms + MARQUEE_PAUSE_END_MS - t;
  } else {
    offset = (cycle_ms - t) / MARQUEE_REWIND_MS_PER_PX;
    sleep_ms = MARQUEE_TICK_MS;
  }
  if (offset != marquee->offset) {
    marquee->offset = offset;
    layer_mark_dirty(&status_bar_layer->layer);
  }
  marquee->elapsed_ms += sleep_ms;
  marquee->timer = app_timer_register(sleep_ms, prv_marquee_cb, status_bar_layer);
}

// Narrows [min_x, max_x] to what a round display shows halfway down the capitals
static void prv_round_visible_range(GContext *ctx, GFont font, int16_t text_y, int16_t text_h,
                                    int16_t *min_x, int16_t *max_x) {
  const PlatformType platform = process_manager_current_platform();
  const bool is_round = PBL_PLATFORM_SWITCH(platform,
                                            /*aplite*/ false,
                                            /*basalt*/ false,
                                            /*chalk*/ true,
                                            /*diorite*/ false,
                                            /*emery*/ false,
                                            /*flint*/ false,
                                            /*gabbro*/ true);
  if (!is_round) {
    return;
  }

  const GSize fb_size = graphics_context_get_framebuffer_size(ctx);
  const int32_t radius = fb_size.w / 2;
  const int32_t cap_top = text_y + fonts_get_font_cap_offset(font);
  const int32_t screen_y = ctx->draw_state.drawing_box.origin.y + (cap_top + text_y + text_h) / 2;
  const int32_t dy = radius - screen_y;
  if (dy <= 0) {
    return;
  }
  const int32_t half = (dy < radius) ? integer_sqrt(radius * radius - dy * dy) : 0;
  const int16_t center_x = radius - ctx->draw_state.drawing_box.origin.x;
  *min_x = PBL_MAX(*min_x, center_x - half + ROUND_TITLE_EDGE_MARGIN);
  *max_x = PBL_MIN(*max_x, center_x + half - ROUND_TITLE_EDGE_MARGIN);
}

// Returns false if the title fits the visible part of a round display
static bool prv_render_round_title(GContext *ctx, const StatusBarTextFormat *text_format,
                                   StatusBarLayer *status_bar_layer, int16_t min_x, int16_t max_x,
                                   int16_t y, int16_t height, const char *text) {
  int16_t vis_min_x = min_x;
  int16_t vis_max_x = max_x;
  prv_round_visible_range(ctx, text_format->font, y, height, &vis_min_x, &vis_max_x);
  const int16_t vis_w = vis_max_x - vis_min_x;
  if (vis_w <= 0) {
    return false;
  }

  const GSize text_size = graphics_text_layout_get_max_used_size(
      ctx, text, text_format->font, GRect(0, 0, INT16_MAX, height), GTextOverflowModeFill,
      GTextAlignmentLeft, nullptr);
  const int16_t span = PBL_MAX(text_size.w - vis_w, 0);

  if (status_bar_layer && (!status_bar_layer->marquee || span != status_bar_layer->marquee->span)) {
    prv_marquee_stop(status_bar_layer);
    if (span > 0) {
      StatusBarMarquee *marquee = applib_zalloc(sizeof(StatusBarMarquee));
      if (marquee) {
        marquee->span = span;
        marquee->timer = app_timer_register(MARQUEE_TICK_MS, prv_marquee_cb, status_bar_layer);
        status_bar_layer->marquee = marquee;
      }
    }
  }

  if (span == 0) {
    return false;
  }

  const StatusBarMarquee *marquee = status_bar_layer ? status_bar_layer->marquee : nullptr;
  if (marquee && marquee->timer) {
    const GRect saved_clip = ctx->draw_state.clip_box;
    GRect clip = GRect(ctx->draw_state.drawing_box.origin.x + vis_min_x, saved_clip.origin.y, vis_w,
                       saved_clip.size.h);
    grect_clip(&clip, &saved_clip);
    ctx->draw_state.clip_box = clip;
    graphics_draw_text(ctx, text, text_format->font,
                       GRect(vis_min_x - marquee->offset, y, text_size.w, height),
                       GTextOverflowModeFill, GTextAlignmentLeft, nullptr);
    ctx->draw_state.clip_box = saved_clip;
  } else {
    graphics_draw_text(ctx, text, text_format->font, GRect(vis_min_x, y, vis_w, height),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, nullptr);
  }
  return true;
}

// Calculate position and renders text
static void prv_status_bar_layer_render_text(GContext *ctx, const StatusBarLayerConfig *config,
                                             StatusBarLayer *status_bar_layer, bool is_title,
                                             int16_t min_x, int16_t max_x, int16_t min_y,
                                             int16_t max_y, char *data) {
  const StatusBarTextFormat text_format = prv_get_text_format(config, is_title);
  const GFont font = text_format.font;
  const uint8_t font_height = fonts_get_font_height(font);
  const int16_t center = (max_x + min_x) / 2;
  const int16_t left_width = center - min_x;
  const int16_t right_width = max_x - center;
  // Use larger distance from the center to min_x or max_x as half of the width (odd num pixels)
  const int16_t width = 2 * PBL_MAX(left_width, right_width);
  // starting point of text needs to be half width left of the center.
  const int16_t x_start = center - width / 2;
  int16_t y;
  if (config && prv_mode_has_large_clock(config->mode)) {
    // Center vertically in the taller bar. (font_height - 4) / 4 compensates
    // Gothic's top leading so the glyph looks optically centered; this can
    // produce a slightly negative y, which the draw context clips (intentional
    // — tune against QEMU screenshots if it reads high/low).
    // gabbro's round display needs a few extra px so the time clears the curve.
    const PlatformType platform = process_manager_current_platform();
    const int16_t large_bold_y_nudge = PBL_PLATFORM_SWITCH(platform,
                                                           /*aplite*/ 0,
                                                           /*basalt*/ 0,
                                                           /*chalk*/ 0,
                                                           /*diorite*/ 0,
                                                           /*emery*/ 0,
                                                           /*flint*/ 0,
                                                           /*gabbro*/ 3);
    y = min_y + (max_y - min_y - font_height) / 2 - (font_height - 4) / 4 + large_bold_y_nudge;
  } else {
    // Default: bottom-aligned with separator-area padding.
    y = min_y + max_y - (2 * STATUS_BAR_LAYER_SEPARATOR_Y_OFFSET) - font_height;
  }
  if (is_title && prv_render_round_title(ctx, &text_format, status_bar_layer, min_x, max_x, y,
                                         font_height, data)) {
    return;
  }
  const GRect text_box = GRect(x_start, y, width, font_height);
  // In the outlined modes, draw a 1px black outline for legibility over busy backgrounds (e.g.
  // album art): the glyphs are drawn black at the 8 surrounding offsets first, then the foreground
  // on top.
  if (config && prv_mode_is_outlined(config->mode)) {
    static const GPoint k_outline_offsets[] = {
      {-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1},
    };
    graphics_context_set_text_color(ctx, GColorBlack);
    for (unsigned i = 0; i < sizeof(k_outline_offsets) / sizeof(k_outline_offsets[0]); ++i) {
      const GRect box =
          GRect(x_start + k_outline_offsets[i].x, y + k_outline_offsets[i].y, width, font_height);
      graphics_draw_text(ctx, data, font, box, text_format.overflow_mode,
                         text_format.text_alignment, nullptr);
    }
    graphics_context_set_text_color(ctx, config->foreground_color);
  }
  graphics_draw_text(ctx, data, font, text_box, text_format.overflow_mode,
                     text_format.text_alignment, nullptr);
}

// Renders all of StatusBarLayer when layer_mark_dirty triggers LayerUpdateProc
static void prv_render(GContext *ctx, const GRect *bounds, StatusBarLayerConfig *config,
                       StatusBarLayer *status_bar_layer) {
  // define x and y coords of status_bar_layer
  int16_t x_offset_l = bounds->origin.x;
  int16_t x_offset_r = x_offset_l + bounds->size.w;
  int16_t y_offset_top = bounds->origin.y;
  int16_t y_offset_bottom = y_offset_top + bounds->size.h;
  //  TODO: x offset for ICON_MARGINs
  //  for (uint8_t i = 0; i < PBL_ARRAY_SIZE(s_left_icons); ++i) {
  //    x_offset_l += s_left_icons[i](ctx, x_offset_l, GAlignLeft);
  //  }

  // Fill background of status layer using bounds, if color is not transparent
  // TODO: use of gcolor_is_transparent to determine whether or
  if (!gcolor_is_transparent(config->background_color)) {
    graphics_context_set_fill_color(ctx, config->background_color);
    graphics_fill_rect(ctx, bounds);
  }

  // Set context text color and compositing mode
  graphics_context_set_text_color(ctx, config->foreground_color);
  graphics_context_set_compositing_mode(ctx, GCompOpSet);

  // update title buffer with time if in a clock mode
  if (prv_mode_is_clock(config->mode)) {
    clock_copy_time_string(config->title_text_buffer, sizeof(config->title_text_buffer));
  }

  // find width of info text
  GFont info_font = prv_get_text_format(config, false /* is_title */).font;
  GSize max_used_size = graphics_text_layout_get_max_used_size(
      ctx, config->info_text_buffer, info_font, GRect(0, 0, 100, prv_height(config)),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, nullptr);
  int16_t info_text_left_offset =
      (int16_t)(x_offset_r - max_used_size.w - STATUS_BAR_LAYER_INFO_PADDING);
  int16_t info_text_right_offset = (int16_t)(x_offset_r - STATUS_BAR_LAYER_INFO_PADDING);

  if (config->mode != StatusBarLayerModeCustomText) { // draw center text
    graphics_context_set_compositing_mode(ctx, GCompOpAssign);
    StatusBarLayer *marquee_owner =
        (status_bar_layer && !prv_mode_is_clock(config->mode)) ? status_bar_layer : nullptr;
    int16_t title_max_x = x_offset_r;
    // A large clock can reach the info text; move it left just far enough to clear it.
    if (prv_mode_has_large_clock(config->mode) && max_used_size.w > 0) {
      const GFont title_font = prv_get_text_format(config, true /* is_title */).font;
      const int16_t title_width =
          graphics_text_layout_get_max_used_size(ctx, config->title_text_buffer, title_font,
                                                 GRect(0, 0, INT16_MAX, prv_height(config)),
                                                 GTextOverflowModeFill, GTextAlignmentLeft, nullptr)
              .w;
      const int16_t clear_center =
          info_text_left_offset - STATUS_BAR_LAYER_INFO_PADDING - title_width / 2;
      if (clear_center < (x_offset_l + x_offset_r) / 2) {
        title_max_x = 2 * clear_center - x_offset_l;
      }
    }
    prv_status_bar_layer_render_text(ctx, config, marquee_owner, true /* is_title */, x_offset_l,
                                     title_max_x, y_offset_top, y_offset_bottom,
                                     config->title_text_buffer);
  } else { // TODO: here goes center text animations
  }

  // render info text
  prv_status_bar_layer_render_text(ctx, config, status_bar_layer, false /* is_title */,
                                   info_text_left_offset, info_text_right_offset, y_offset_top,
                                   y_offset_bottom, config->info_text_buffer);

  // draw the separator
  if (config->separator.mode != StatusBarLayerSeparatorModeNone) {
    graphics_context_set_stroke_color(ctx, config->foreground_color);
    GPoint origin = {x_offset_l, (int16_t)(y_offset_bottom - STATUS_BAR_LAYER_SEPARATOR_Y_OFFSET)};
    graphics_draw_horizontal_line_dotted(ctx, origin, (uint16_t)x_offset_r);
  }
}

void status_bar_layer_render(GContext *ctx, const GRect *bounds, StatusBarLayerConfig *config) {
  prv_render(ctx, bounds, config, nullptr);
}

bool layer_is_status_bar_layer(Layer *layer) {
  return layer && layer->update_proc == prv_status_bar_layer_render;
}

int16_t status_layer_get_title_text_width(StatusBarLayer *status_bar_layer) {
  // other modes not supported
  PBL_ASSERTN(prv_mode_is_clock(status_bar_layer->config.mode));

  const StatusBarTextFormat text_format =
      prv_get_text_format(&status_bar_layer->config, true /* is_title */);
  char time_text_buffer[TITLE_TEXT_BUFFER_SIZE];
  clock_copy_time_string(time_text_buffer, sizeof(time_text_buffer));
  GContext *ctx = graphics_context_get_current_context();
  return graphics_text_layout_get_max_used_size(
             ctx, time_text_buffer, text_format.font, status_bar_layer->layer.bounds,
             text_format.overflow_mode, text_format.text_alignment, nullptr)
      .w;
}
