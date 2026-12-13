/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/fonts/fonts.h>
#include <pebble/resource/resource.h>
#if !defined(SDK)
#include <font_resource_keys.auto.h>
#endif

//! @addtogroup Graphics
//! @{
//!   @addtogroup Fonts
//!   @{

//! Loads a custom font.
//! @param handle The resource handle of the font to load. See resource_ids.auto.h
//! for a list of resource IDs, and use @c resource_get_handle() to obtain the resource handle.
//! @return An opaque pointer to the loaded font, or a pointer to the default
//! (fallback) font if the specified font cannot be loaded.
//! @see Read the <a href="http://developer.getpebble.com/guides/pebble-apps/resources/">App
//! Resources</a> guide on how to embed a font into your app.
//! @note this may load a font from the flash peripheral into RAM.
GFont fonts_load_custom_font(ResHandle handle);

//! @internal
//! firmware-only access version of fonts_load_custom_font
GFont fonts_load_custom_font_system(ResAppNum app_num, uint32_t resource_id);

//! Unloads the specified custom font and frees the memory that is occupied by
//! it.
//! @note When an application exits, the system automatically unloads all fonts
//! that have been loaded.
//! @param font The font to unload.
void fonts_unload_custom_font(GFont font);

//!   @} // end addtogroup Fonts
//! @} // end addtogroup Graphics
