/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include <pebble/graphics/fonts/fonts.h>

//! Checks the system resources and loads the fallback font.
//! @return 0, or -EIO if the fallback font can't be loaded.
int system_resource_init(void);

bool system_resource_is_valid(void);

//! Kernel-owned counter readable by apps without a syscall.
extern _Atomic uint32_t g_font_language_generation;

//! Invalidates the cached system and language pack fonts after a pack or the language changed.
void system_resource_language_changed(void);

GFont system_resource_get_font(const char *font_key);

//! Gets an extension font of a language pack other than the primary one.
//! @return true if @p font_out holds a loaded font.
bool system_resource_get_language_font(uint32_t base_resource_id, uint8_t slot, FontInfo *font_out);

//! @return true if @p fontinfo is an entry of the system font table.
bool system_resource_is_system_font(const FontInfo *fontinfo);

//! Reloads a font, with the extension of the primary language for system fonts.
void system_resource_reload_font(FontInfo *fontinfo);
