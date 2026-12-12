/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/misc.h>

#include <pebble/applib/graphics/gcontext.h>
#include <pebble/applib/graphics/text_layout_private.h>
#include <pebble/applib/graphics/text_resources.h>

typedef struct FrameBuffer FrameBuffer;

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

//! Sets up @p ctx to draw into @p framebuffer, keeping track of what is drawn into it.
void graphics_context_init(GContext *ctx, FrameBuffer *framebuffer,
                           GContextInitializationMode init_mode);

//! graphics_context_init() of a context that also draws text.
void graphics_text_context_init(GTextContext *ctx, FrameBuffer *framebuffer,
                                GContextInitializationMode init_mode);

//! The frame buffer @p ctx draws into, or NULL.
FrameBuffer *graphics_context_get_framebuffer(GContext *ctx);

//! Sets the frame buffer told what @p ctx draws, NULL for none.
void graphics_context_set_framebuffer(GContext *ctx, FrameBuffer *framebuffer);

//! Gets the size of the backing framebuffer for the graphics context or GSize(PBL_DISPLAY_WIDTH,
//! PBL_DISPLAY_HEIGHT) if there is no backing framebuffer.
GSize graphics_context_get_framebuffer_size(GContext *ctx);
