/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/ui/layer.h>
#include <pebble/ui/kino/player.h>
#include <pebble/ui/kino/reel.h>

struct KinoLayer;
typedef struct KinoLayer KinoLayer;

typedef void (*KinoLayerDidStopCb)(KinoLayer *kino_layer, bool finished, void *context);

typedef struct {
  KinoLayerDidStopCb did_stop;
} KinoLayerCallbacks;

struct KinoLayer {
  Layer layer;
  KinoPlayer player;
  GColor background_color;
  GAlign alignment;
  KinoLayerCallbacks callbacks;
  void *context;
  GDrawCommandProcessor *draw_command_processor;
};

void kino_layer_init(KinoLayer *kino_layer, const GRect *frame);

void kino_layer_deinit(KinoLayer *kino_layer);

KinoLayer *kino_layer_create(GRect frame);

void kino_layer_destroy(KinoLayer *kino_layer);

Layer *kino_layer_get_layer(KinoLayer *kino_layer);

void kino_layer_set_reel(KinoLayer *kino_layer, KinoReel *reel, bool take_ownership);
void kino_layer_set_invert_colors(KinoLayer *kino_layer, bool invert);

//! @internal
//! Swaps black and white in vector icons while system UI is in dark mode, decided when drawing.
//! Replaces any inversion set with \ref kino_layer_set_invert_colors().
void kino_layer_set_colors_follow_theme(KinoLayer *kino_layer);

//! @internal
//! The processor behind \ref kino_layer_set_colors_follow_theme(), for vector images drawn without
//! a kino layer.
GDrawCommandProcessor *kino_layer_get_theme_draw_command_processor(void);

//! @internal
void kino_layer_set_reel_with_resource(KinoLayer *kino_layer, uint32_t resource_id);
void kino_layer_set_reel_with_resource_system(KinoLayer *kino_layer, ResAppNum app_num,
                                              uint32_t resource_id, bool invert);

KinoReel *kino_layer_get_reel(KinoLayer *kino_layer);

KinoPlayer *kino_layer_get_player(KinoLayer *kino_layer);

GColor kino_layer_get_background_color(KinoLayer *kino_layer);

GAlign kino_layer_get_alignment(KinoLayer *kino_layer);

void kino_layer_set_alignment(KinoLayer *kino_layer, GAlign alignment);

void kino_layer_set_background_color(KinoLayer *kino_layer, GColor color);

void kino_layer_play(KinoLayer *kino_layer);

void kino_layer_play_section(KinoLayer *kino_layer, uint32_t from_position, uint32_t to_position);

ImmutableAnimation *kino_layer_create_play_animation(KinoLayer *kino_layer);

ImmutableAnimation *kino_layer_create_play_section_animation(KinoLayer *kino_layer,
                                                             uint32_t from_position,
                                                             uint32_t to_position);

void kino_layer_pause(KinoLayer *kino_layer);

void kino_layer_rewind(KinoLayer *kino_layer);

GRect kino_layer_get_reel_bounds(KinoLayer *kino_layer);

void kino_layer_set_callbacks(KinoLayer *kino_layer, KinoLayerCallbacks callbacks, void *context);
