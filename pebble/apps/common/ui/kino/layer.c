/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/shell/system_theme.h>
#include <pebble/ui/kino/layer.h>

APPLIB_TYPE_SIZE(KinoLayer, 0, 164);

static void prv_invert_pdc_colors(GDrawCommandProcessor *processor, GDrawCommand *processed_command,
                                  size_t processed_command_max_size, const GDrawCommandList *list,
                                  const GDrawCommand *command) {
  gdraw_command_set_stroke_color(
      processed_command, gcolor_invert(gdraw_command_get_stroke_color((GDrawCommand *)command)));
  gdraw_command_set_fill_color(
      processed_command, gcolor_invert(gdraw_command_get_fill_color((GDrawCommand *)command)));
}

static GDrawCommandProcessor s_invert_processor = {
  .command = prv_invert_pdc_colors,
};

static void prv_theme_pdc_colors(GDrawCommandProcessor *processor, GDrawCommand *processed_command,
                                 size_t processed_command_max_size, const GDrawCommandList *list,
                                 const GDrawCommand *command) {
  if (!system_theme_is_dark_mode()) {
    return;
  }

  // Only black and white swap, so accent colors and grays keep their meaning
  GColor stroke = gdraw_command_get_stroke_color(processed_command);
  if (gcolor_equal(stroke, GColorBlack) || gcolor_equal(stroke, GColorWhite)) {
    gdraw_command_set_stroke_color(processed_command, gcolor_invert(stroke));
  }
  GColor fill = gdraw_command_get_fill_color(processed_command);
  if (gcolor_equal(fill, GColorBlack) || gcolor_equal(fill, GColorWhite)) {
    gdraw_command_set_fill_color(processed_command, gcolor_invert(fill));
  }
}

static GDrawCommandProcessor s_theme_processor = {
  .command = prv_theme_pdc_colors,
};

// Bitmap counterpart of prv_theme_pdc_colors(). Draws from a copy, so the bitmap is left untouched
typedef struct {
  GBitmapProcessor processor;
  GBitmap bitmap;
  GColor palette[16];
  GCompOp compositing_mode;
} ThemeBitmapProcessor;

static void prv_theme_bitmap_pre(GBitmapProcessor *processor, GContext *ctx,
                                 const GBitmap **bitmap_to_use, GRect *global_grect_to_use) {
  ThemeBitmapProcessor *theme = (ThemeBitmapProcessor *)processor;
  theme->compositing_mode = ctx->draw_state.compositing_mode;
  if (!system_theme_is_dark_mode()) {
    return;
  }

  const GBitmapFormat format = gbitmap_get_format(*bitmap_to_use);
  if (format == GBitmapFormat1Bit) {
    graphics_context_set_compositing_mode(ctx, GCompOpAssignInverted);
    return;
  }
  if (format != GBitmapFormat1BitPalette && format != GBitmapFormat2BitPalette &&
      format != GBitmapFormat4BitPalette) {
    return;
  }

  theme->bitmap = **bitmap_to_use;
  const unsigned int num_colors = 1 << gbitmap_get_bits_per_pixel(format);
  for (unsigned int i = 0; i < num_colors; i++) {
    const GColor color = theme->bitmap.palette[i];
    theme->palette[i] = (gcolor_equal(color, GColorBlack) || gcolor_equal(color, GColorWhite))
                            ? gcolor_invert(color)
                            : color;
  }
  theme->bitmap.palette = theme->palette;
  *bitmap_to_use = &theme->bitmap;
}

static void prv_theme_bitmap_post(GBitmapProcessor *processor, GContext *ctx,
                                  const GBitmap *bitmap_used,
                                  const GRect *global_clipped_grect_used) {
  ThemeBitmapProcessor *theme = (ThemeBitmapProcessor *)processor;
  graphics_context_set_compositing_mode(ctx, theme->compositing_mode);
}

GDrawCommandProcessor *kino_layer_get_theme_draw_command_processor(void) {
  return &s_theme_processor;
}

static void prv_update_proc(Layer *layer, GContext *ctx) {
  KinoLayer *kino_layer = (KinoLayer *)layer;

  // Fill background
  if (kino_layer->background_color.a != 0) {
    graphics_context_set_fill_color(ctx, kino_layer->background_color);
    graphics_fill_rect(ctx, &kino_layer->layer.bounds);
  }

  // Draw Reel
  KinoReel *reel = kino_player_get_reel(&kino_layer->player);
  if (reel == nullptr) {
    return;
  }

  const GRect reel_bounds = kino_layer_get_reel_bounds(kino_layer);

  ThemeBitmapProcessor theme_bitmap = {
    .processor = {.pre = prv_theme_bitmap_pre, .post = prv_theme_bitmap_post},
  };
  KinoReelProcessor processor = {
    .bitmap_processor = kino_layer->draw_command_processor == &s_theme_processor
                            ? &theme_bitmap.processor
                            : nullptr,
    .draw_command_processor = kino_layer->draw_command_processor,
  };
  kino_player_draw_processed(&kino_layer->player, ctx, reel_bounds.origin, &processor);
}

//////////////////////
// Player Callbacks
//////////////////////

static void prv_player_frame_did_change(KinoPlayer *player, void *context) {
  KinoLayer *kino_layer = context;
  layer_mark_dirty((Layer *)kino_layer);
}

static void prv_player_did_stop(KinoPlayer *player, bool finished, void *context) {
  KinoLayer *kino_layer = context;
  if (kino_layer->callbacks.did_stop) {
    kino_layer->callbacks.did_stop(kino_layer, finished, kino_layer->context);
  }
}

///////////////////////////////////////////
// Kino Layer API
///////////////////////////////////////////

void kino_layer_init(KinoLayer *kino_layer, const GRect *frame) {
  *kino_layer = (KinoLayer){};
  // init layer
  layer_init(&kino_layer->layer, frame);
  layer_set_update_proc(&kino_layer->layer, prv_update_proc);
  // init kino layer
  kino_layer->background_color = GColorClear;
  // init kino player
  kino_player_set_callbacks(&kino_layer->player,
                            (KinoPlayerCallbacks){
                              .frame_did_change = prv_player_frame_did_change,
                              .did_stop = prv_player_did_stop,
                            },
                            kino_layer);
}

void kino_layer_deinit(KinoLayer *kino_layer) {
  kino_player_deinit(&kino_layer->player);
  layer_deinit(&kino_layer->layer);
}

KinoLayer *kino_layer_create(GRect frame) {
  KinoLayer *layer = applib_type_malloc(KinoLayer);
  if (layer) {
    kino_layer_init(layer, &frame);
  }

  return layer;
}

void kino_layer_destroy(KinoLayer *kino_layer) {
  if (kino_layer == nullptr) {
    return;
  }

  kino_layer_deinit(kino_layer);
  applib_free(kino_layer);
}

Layer *kino_layer_get_layer(KinoLayer *kino_layer) {
  if (kino_layer) {
    return &kino_layer->layer;
  } else {
    return nullptr;
  }
}

void kino_layer_set_reel(KinoLayer *kino_layer, KinoReel *reel, bool take_ownership) {
  kino_player_set_reel(&kino_layer->player, reel, take_ownership);
}

void kino_layer_set_invert_colors(KinoLayer *kino_layer, bool invert) {
  kino_layer->draw_command_processor = invert ? &s_invert_processor : nullptr;
}

void kino_layer_set_colors_follow_theme(KinoLayer *kino_layer) {
  kino_layer->draw_command_processor = &s_theme_processor;
}

void kino_layer_set_reel_with_resource(KinoLayer *kino_layer, uint32_t resource_id) {
  kino_player_set_reel_with_resource(&kino_layer->player, resource_id);
}

void kino_layer_set_reel_with_resource_system(KinoLayer *kino_layer, ResAppNum app_num,
                                              uint32_t resource_id, bool invert) {
  kino_layer_set_invert_colors(kino_layer, invert);
  kino_player_set_reel_with_resource_system(&kino_layer->player, app_num, resource_id);
}

KinoReel *kino_layer_get_reel(KinoLayer *kino_layer) {
  return kino_player_get_reel(&kino_layer->player);
}

KinoPlayer *kino_layer_get_player(KinoLayer *kino_layer) {
  return &kino_layer->player;
}

void kino_layer_set_alignment(KinoLayer *kino_layer, GAlign alignment) {
  kino_layer->alignment = alignment;
  layer_mark_dirty(&kino_layer->layer);
}

void kino_layer_set_background_color(KinoLayer *kino_layer, GColor color) {
  kino_layer->background_color = color;
  layer_mark_dirty(&kino_layer->layer);
}

void kino_layer_play(KinoLayer *kino_layer) {
  kino_player_play(&kino_layer->player);
}

void kino_layer_play_section(KinoLayer *kino_layer, uint32_t from_position, uint32_t to_position) {
  kino_player_play_section(&kino_layer->player, from_position, to_position);
}

ImmutableAnimation *kino_layer_create_play_animation(KinoLayer *kino_layer) {
  return kino_player_create_play_animation(&kino_layer->player);
}

ImmutableAnimation *kino_layer_create_play_section_animation(KinoLayer *kino_layer,
                                                             uint32_t from_position,
                                                             uint32_t to_position) {
  return kino_player_create_play_section_animation(&kino_layer->player, from_position, to_position);
}

void kino_layer_pause(KinoLayer *kino_layer) {
  kino_player_pause(&kino_layer->player);
}

void kino_layer_rewind(KinoLayer *kino_layer) {
  kino_player_rewind(&kino_layer->player);
}

GColor kino_layer_get_background_color(KinoLayer *kino_layer) {
  return kino_layer->background_color;
}

GAlign kino_layer_get_alignment(KinoLayer *kino_layer) {
  return kino_layer->alignment;
}

GRect kino_layer_get_reel_bounds(KinoLayer *kino_layer) {
  KinoPlayer *player = kino_layer_get_player(kino_layer);
  KinoReel *reel = player ? kino_player_get_reel(player) : nullptr;
  if (!reel) {
    return GRectZero;
  }

  const GSize size = kino_reel_get_size(reel);
  GRect rect = (GRect){{0, 0}, size};
  grect_align(&rect, &kino_layer->layer.bounds, kino_layer->alignment, false /*clips*/);
  return rect;
}

void kino_layer_set_callbacks(KinoLayer *kino_layer, KinoLayerCallbacks callbacks, void *context) {
  kino_layer->callbacks = callbacks;
  kino_layer->context = context;
}
