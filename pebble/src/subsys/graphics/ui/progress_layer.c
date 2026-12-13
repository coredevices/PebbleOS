/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/math.h>

#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/progress_layer.h>
#include <pebble/shell/system_theme.h>

static int16_t scale_progress_bar_width_px(unsigned int progress_percent, int16_t rect_width_px) {
  return ((progress_percent * (rect_width_px)) / 100);
}

void progress_layer_set_progress(ProgressLayer *progress_layer, unsigned int progress_percent) {
  // Can't use the clip macro here because it fails with uints
  progress_layer->progress_percent = PBL_MIN(100, progress_percent);
  layer_mark_dirty(&progress_layer->layer);
}

void progress_layer_update_proc(Layer *layer, GContext *ctx) {
  ProgressLayer *progress_layer = (ProgressLayer *)layer;
  const GRect *bounds = &progress_layer->layer.bounds;

  int16_t progress_bar_width_px =
      scale_progress_bar_width_px(progress_layer->progress_percent, bounds->size.w);
  const GRect progress_bar =
      GRect(bounds->origin.x, bounds->origin.y, progress_bar_width_px, bounds->size.h);

  if (progress_layer->layer.follows_theme) {
    progress_layer->foreground_color = system_theme_get_fg_color();
    progress_layer->background_color = system_theme_get_bg_color();
  }

  const int16_t corner_radius = progress_layer->corner_radius;
  graphics_context_set_fill_color(ctx, progress_layer->background_color);
  graphics_fill_round_rect(ctx, bounds, corner_radius, GCornersAll);

  // Draw the progress bar
  graphics_context_set_fill_color(ctx, progress_layer->foreground_color);
  graphics_fill_round_rect(ctx, &progress_bar, corner_radius, GCornersAll);

#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 1
  graphics_context_set_stroke_color(ctx, progress_layer->foreground_color);
  graphics_draw_round_rect(ctx, bounds, corner_radius);
#endif
}

void progress_layer_init(ProgressLayer *progress_layer, const GRect *frame) {
  *progress_layer = (ProgressLayer){};

  layer_init(&progress_layer->layer, frame);
  progress_layer->layer.update_proc = progress_layer_update_proc;
  progress_layer->foreground_color = GColorBlack;
  progress_layer->background_color = GColorWhite;
  progress_layer->layer.follows_theme = system_theme_is_system_ui();
  progress_layer->corner_radius = 1;
}

void progress_layer_deinit(ProgressLayer *progress_layer) {
  layer_deinit(&progress_layer->layer);
}

void progress_layer_set_foreground_color(ProgressLayer *progress_layer, GColor color) {
  progress_layer->foreground_color = color;
  progress_layer->layer.follows_theme = false;
}

void progress_layer_set_background_color(ProgressLayer *progress_layer, GColor color) {
  progress_layer->background_color = color;
  progress_layer->layer.follows_theme = false;
}

void progress_layer_set_corner_radius(ProgressLayer *progress_layer, uint16_t corner_radius) {
  progress_layer->corner_radius = corner_radius;
}
