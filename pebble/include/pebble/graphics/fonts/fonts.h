/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/fonts/private.h>

//! @addtogroup Graphics
//! @{
//!   @addtogroup Fonts
//! @see \ref TextLayer
//! @see \ref TextDrawing
//! @see \ref text_layer_set_font
//! @see \ref graphics_draw_text
//!   @{

//! Pointer to opaque font data structure.
//! @see \ref fonts_load_custom_font()
//! @see \ref text_layer_set_font()
//! @see \ref graphics_draw_text()
typedef FontInfo *GFont;

//! @internal
//! Gets the fallback system font (14pt Raster Gothic)
GFont fonts_get_fallback_font(void);

//! Loads a system font corresponding to the specified font key.
//! @param font_key The string key of the font to load. See
//! <a href="https://developer.pebble.com/guides/app-resources/system-fonts/">System
//! Fonts</a> guide for a list of system fonts.
//! @return An opaque pointer to the loaded font, or, a pointer to the default
//! (fallback) font if the specified font cannot be loaded.
//! @note This may load a font from the flash peripheral into RAM.
GFont fonts_get_system_font(const char *font_key);

//! @internal
//! Gets the largest loadable system emoji font whose height is <= font_size.
//! @return NULL if no such font could be loaded.
GFont fonts_get_system_emoji_font_for_size(unsigned int font_size);

//! @internal
//! Loads @p font again after the resource it lives in changed.
void fonts_reload_font(GFont font);

//! @internal
//! Fills @p font with the font extending system font @p base_resource_id in @p slot, less than
//! CONFIG_GRAPHICS_TEXT_EXTRA_FONTS.
//! @return Whether there is one
bool fonts_get_extra_font(uint32_t base_resource_id, uint8_t slot, GFont font);

//! @internal
//! Changes whenever the fonts extending system fonts change.
uint32_t fonts_get_extra_fonts_generation(void);

//! @internal
uint8_t fonts_get_font_height(GFont font);

//! @internal
// Get the vertical offset of the top of the font's caps from the origin of a text frame
// Currently only an approximation
int16_t fonts_get_font_cap_offset(GFont font);

//!   @} // end addtogroup Fonts
//! @} // end addtogroup Graphics
