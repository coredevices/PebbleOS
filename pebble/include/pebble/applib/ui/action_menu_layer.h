/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/preferred_content_size.h>
#include <pebble/applib/ui/action_menu_window.h>
#include <pebble/applib/ui/animation.h>
#include <pebble/applib/ui/layer.h>
#include <pebble/applib/ui/menu_layer.h>
#include <pebble/applib/ui/window_private.h>

#define ACTION_MENU_GLYPH_SCRATCH_SIZE 32

//! Draws `label` (one emoji) at twice its size, centred in `cell`. `pixels` is scratch space of
//! ACTION_MENU_GLYPH_SCRATCH_SIZE squared bytes. Draws nothing on black and white screens.
void action_menu_draw_scaled_glyph(GContext *ctx, const char *label, GFont font, const GRect *cell,
                                   uint8_t *pixels, GColor text_color);

typedef void (*ActionMenuLayerCallback)(const ActionMenuItem *item, void *context);

typedef struct {
  ActionMenuLayerCallback select;
  ActionMenuLayerCallback selection_changed;
} ActionMenuLayerCallbacks;

typedef struct {
  ActionMenuAlign align;
  GFont font;
  int16_t *item_heights;
} ActionMenuLayoutCache;

typedef struct {
  struct Animation *animation;

  int16_t top_offset_y;
  int16_t bottom_offset_y;
  int16_t current_offset_y;

  GBitmap fade_top;
  GBitmap fade_bottom;
} ActionMenuItemAnimation;

typedef struct {
  Layer layer;
  MenuLayer menu_layer;
  int selected_index;
  unsigned separator_index;
  ActionMenuLayerCallbacks callbacks;

  const ActionMenuItem *items;
  int num_items;

  //! @internal
  ActionMenuLayoutCache layout_cache;
  //! @internal
  ActionMenuItemAnimation item_animation;

  const ActionMenuItem *short_items;
  int num_short_items;
  //! @internal
  bool glyph_grid;
  //! @internal
  PreferredContentSize content_size;
  void *context;
} ActionMenuLayer;

ActionMenuLayer *action_menu_layer_create(GRect frame);

void action_menu_layer_set_callback(ActionMenuLayer *aml, ActionMenuLayerCallback cb,
                                    void *context);

void action_menu_layer_set_callbacks(ActionMenuLayer *aml, ActionMenuLayerCallbacks callbacks,
                                     void *context);

void action_menu_layer_notify_selection_changed(ActionMenuLayer *aml);

void action_menu_layer_set_align(ActionMenuLayer *aml, ActionMenuAlign align);

void action_menu_layer_set_items(ActionMenuLayer *aml, const ActionMenuItem *items, int num_items,
                                 unsigned default_selected_item, unsigned separator_index);

void action_menu_layer_click_config_provider(ActionMenuLayer *aml);

void action_menu_layer_destroy(ActionMenuLayer *aml);

void action_menu_layer_set_short_items(ActionMenuLayer *aml, const ActionMenuItem *items,
                                       int num_items, unsigned default_selected_item);

//! Show short items as enlarged single glyphs where the display supports it.
//! Takes effect on the next call to action_menu_layer_set_short_items().
void action_menu_layer_set_glyph_grid(ActionMenuLayer *aml, bool glyph_grid);

//! Render items at the given content size, or follow the system Text Size setting with
//! NumPreferredContentSizes (the default). Item heights update on the next call to
//! action_menu_layer_set_items() or action_menu_layer_set_short_items().
void action_menu_layer_set_content_size(ActionMenuLayer *aml, PreferredContentSize size);

void action_menu_layer_init(ActionMenuLayer *aml, const GRect *frame);

void action_menu_layer_deinit(ActionMenuLayer *aml);
