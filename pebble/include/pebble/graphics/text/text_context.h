/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/misc.h>

#include <pebble/graphics/draw/gcontext.h>
#include <pebble/graphics/text/text_layout_private.h>
#include <pebble/graphics/text/text_resources.h>

//! A graphics context that also draws text.
typedef struct GTextContext {
  GContext gcontext;
  TextDrawState text_draw_state;
  FontCache font_cache;
} GTextContext;

//! The context drawing text with @p ctx, which must be the one of a GTextContext.
static inline GTextContext *graphics_text_context_from(GContext *ctx) {
  return PBL_CONTAINER_OF(ctx, GTextContext, gcontext);
}
