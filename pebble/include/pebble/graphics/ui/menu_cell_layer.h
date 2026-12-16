/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/api/menu_layer.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/text/text.h>
#include <pebble/graphics/ui/content_size.h>
#include <pebble/graphics/ui/layer.h>

//! @file menu_layer.h
//! @addtogroup UI
//! @{
//!   @addtogroup Layer Layers
//!   @{
//!     @addtogroup MenuLayer
//!   @{

//! @internal
//! MenuCellLayer is a virtual layer until it is actually implemented

typedef enum MenuCellLayerIconAlign {
  MenuCellLayerIconAlign_Left = GAlignLeft,
  MenuCellLayerIconAlign_Right = GAlignRight,
  MenuCellLayerIconAlign_TopLeft = GAlignTopLeft,
#if CONFIG_GRAPHICS_DISPLAY_ROUND
  MenuCellLayerIconAlign_Top = GAlignTop,
#endif
} MenuCellLayerIconAlign;

typedef struct MenuCellLayerConfig {
  const char *title;
  const char *subtitle;
  const char *value;
  GFont title_font;
  GFont value_font;
  GFont subtitle_font;
  GTextOverflowMode overflow_mode;

  GBitmap *icon;
  MenuCellLayerIconAlign icon_align;
  const GBoxModel *icon_box_model;
  bool icon_form_fit;

  int horizontal_inset;
} MenuCellLayerConfig;

/////////////////////////////
// Cell Drawing functions

void menu_cell_layer_draw(GContext *ctx, const Layer *cell_layer,
                          const MenuCellLayerConfig *config);

//! Cell drawing function similar to \ref menu_cell_basic_draw with the icon drawn on the right
//! Section drawing function to draw a basic section cell with the title, subtitle, and icon of
//! the section.
//! Call this function inside the `.draw_row` callback implementation, see \ref MenuLayerCallbacks
//! @param ctx The destination graphics context
//! @param cell_layer The layer of the cell to draw
//! @param title If non-null, draws a title in larger text (24 points, bold
//! Raster Gothic system font).
//! @param subtitle If non-null, draws a subtitle in smaller text (18 points,
//! Raster Gothic system font). If `NULL`, the title will be centered vertically
//! inside the menu cell.
//! @param icon If non-null, draws an icon to the right of the text. If `NULL`,
//! the icon will be omitted and the leftover space is used for the title and
//! subtitle.
void menu_cell_basic_draw_icon_right(GContext *ctx, const Layer *cell_layer, const char *title,
                                     const char *subtitle, GBitmap *icon);

//! @internal
//! Cell drawing function similar to \ref menu_cell_basic_draw_with_value and
//! \ref menu_cell_basic_draw_icon_right, except with specifiable fonts.
void menu_cell_basic_draw_custom(GContext *ctx, const Layer *cell_layer, GFont const title_font,
                                 const char *title, GFont const value_font, const char *value,
                                 GFont const subtitle_font, const char *subtitle, GBitmap *icon,
                                 bool icon_on_right, GTextOverflowMode overflow_mode);

//! Default cell height in pixels.
int16_t menu_cell_basic_cell_height(void);

//! "Small" cell height in pixels.
int16_t menu_cell_small_cell_height(void);

//! @internal
//! "Small" cell height in pixels at the given content size.
int16_t menu_cell_small_cell_height_for_size(PreferredContentSize size);

//! Default menu separator height in pixels
#define MENU_CELL_BASIC_SEPARATOR_HEIGHT ((const int16_t)0)

//! Default cell horizontal inset in pixels.
int16_t menu_cell_basic_horizontal_inset(void);

//! @internal
//! Default cell horizontal inset in pixels at the given content size.
int16_t menu_cell_basic_horizontal_inset_for_size(PreferredContentSize size);

#define MENU_CELL_ROUND_FOCUSED_HORIZONTAL_INSET   ((const int16_t)16)
#define MENU_CELL_ROUND_UNFOCUSED_HORIZONTAL_INSET ((const int16_t)34)

//!     @} // end addtogroup MenuLayer
//!   @} // end addtogroup Layer
//! @} // end addtogroup UI
