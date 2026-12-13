/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>

#include <pbl/kernel/compiler.h>

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/graphics/text_resources.h>
#include <pebble/graphics/fonts/fonts_private.h>

PBL_WEAK void render_glyph(GContext *ctx, uint32_t codepoint, FontInfo *font, GRect cursor) {
}
