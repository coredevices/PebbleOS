/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/draw/gtypes.h>
#include <pebble/graphics/fonts/codepoint.h>
#include <pebble/graphics/fonts/private.h>

typedef struct GContext GContext;

typedef void (*SpecialCodepointHandlerCb)(GContext *ctx, Codepoint codepoint, GRect cursor,
                                          void *context);

typedef struct TextRenderState {
  SpecialCodepointHandlerCb special_codepoint_handler_cb;
  void *special_codepoint_handler_context;
} TextRenderState;

void render_glyph(GContext *const ctx, const uint32_t codepoint, FontInfo *const font,
                  const GRect cursor);
