/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/fonts/codepoint.h>
#include <pebble/graphics/fonts/fonts_private.h>

typedef struct GContext GContext;

typedef void (*SpecialCodepointHandlerCb)(GContext *ctx, Codepoint codepoint, GRect cursor,
                                          void *context);

void render_glyph(GContext *const ctx, const uint32_t codepoint, FontInfo *const font,
                  const GRect cursor);
