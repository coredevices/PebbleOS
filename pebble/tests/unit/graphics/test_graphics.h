/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/applib/graphics/graphics_context.h>
#include <pebble/applib/graphics/gtypes.h>

#define GRAPHICS_FIXTURE_PATH     "graphics"
#define GRAPHICS_FIXTURE_OUT_PATH ".."

extern GContext *s_app_state_get_graphics_context;

static inline void test_graphics_context_reset(GContext *ctx, FrameBuffer *framebuffer) {
  graphics_context_init(ctx, framebuffer, GContextInitializationMode_App);
  framebuffer_clear(framebuffer);
}

static inline void test_graphics_context_init(GContext *ctx, FrameBuffer *framebuffer) {
  test_graphics_context_reset(ctx, framebuffer);
  s_app_state_get_graphics_context = ctx; // needed by app_state_get_graphics_context
  graphics_context_set_antialiased(ctx, false);
}

// For contexts that draw text
static inline void test_gcontext_reset(GTextContext *ctx, FrameBuffer *framebuffer) {
  graphics_text_context_init(ctx, framebuffer, GContextInitializationMode_App);
  framebuffer_clear(framebuffer);
}

static inline void test_gcontext_init(GTextContext *ctx, FrameBuffer *framebuffer) {
  test_gcontext_reset(ctx, framebuffer);
  s_app_state_get_graphics_context = &ctx->gcontext;
  graphics_context_set_antialiased(&ctx->gcontext, false);
}
