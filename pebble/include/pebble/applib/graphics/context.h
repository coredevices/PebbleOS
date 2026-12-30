/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/app.h>
#include <pebble/graphics/draw/gcontext.h>
#include <pebble/graphics/text/context.h>

typedef struct FrameBuffer FrameBuffer;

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
