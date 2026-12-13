/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/state.h
//! What the subsystem keeps for each process using it. The application holds one state per
//! process and returns the caller's from graphics_get_state().

#pragma once

#include <stdbool.h>

#if CONFIG_GRAPHICS_ANIMATION
#include <pebble/graphics/animation/private.h>
#endif
#if CONFIG_GRAPHICS_TEXT
#include <pebble/graphics/text/render.h>
#endif
#if CONFIG_GRAPHICS_UI
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/menu_text_scroll.h>
#endif

typedef struct GraphicsState {
#if CONFIG_GRAPHICS_TEXT
  TextRenderState text_render;
  bool text_perimeter_debugging_enabled;
#endif
#if CONFIG_GRAPHICS_ANIMATION
  AnimationState animation;
#endif
#if CONFIG_GRAPHICS_UI
  //! Scratch space to walk layer trees without recursion
  Layer *layer_tree_stack[LAYER_TREE_STACK_SIZE];
  MenuTextScroll menu_text_scroll;
#endif
} GraphicsState;

//! The state of the calling process.
GraphicsState *graphics_get_state(void);
