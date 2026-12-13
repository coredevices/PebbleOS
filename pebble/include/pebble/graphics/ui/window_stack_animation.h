/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/animation/animation.h>
#include <pebble/graphics/animation/property_animation_private.h>
#include <pebble/graphics/ui/layer.h>
#include <pebble/graphics/ui/window.h>

typedef struct WindowTransitioningContext WindowTransitioningContext;

typedef Animation *(*WindowTransitionImplementationCreateAnimationFunc)(
    WindowTransitioningContext *context);
typedef void (*WindowTransitionImplementationRenderFunc)(WindowTransitioningContext *context,
                                                         GContext *ctx);

// NOTE: container layer not yet implemented - once there:
// can assume
//   context.window_from.layer.parent == context.container_layer &&
//   context.window_from.layer.parent == context.container_layer
// needs to
//   create an animation that drives the visible transition
//   (e.g. by moving context.window_to.layer.frame)
//   call context.window_from.handlers.disappear and context.window_to.handlers.appear et al.
// doesn't need to
//   restore context.window_from.layer.frame (framework will do that)
// if no animation is returned by .create_animation, the windows will be replaced immediately
typedef struct {
  WindowTransitionImplementationCreateAnimationFunc create_animation;
  WindowTransitionImplementationRenderFunc render;
} WindowTransitionImplementation;

typedef struct WindowTransitioningContext {
  Layer *container_layer;
  Window *window_from;
  Window *window_to;
  //! helper vars to patch dirty pixels in the framebuffer
  int16_t window_from_last_x;
  int16_t window_to_last_x;
  //! provide backwards compatibility for 2.x apps that take window.frame during a transition
  //! to position their UI elements
  GPoint window_to_displacement;
  //! Animation attached to the transitioning context
  Animation *animation;
  //! Window transition implementation
  const WindowTransitionImplementation *implementation;
} WindowTransitioningContext;

const WindowTransitionImplementation *window_transition_get_default_push_implementation(void);
const WindowTransitionImplementation *window_transition_get_default_pop_implementation(void);
extern const WindowTransitionImplementation g_window_transition_none_implementation;

void window_transition_context_appearance_call_all(WindowTransitioningContext *ctx);

//! Duration of the round window transitions, which the compositor's match
#define WINDOW_TRANSITION_ROUND_DURATION_MS (6 * ANIMATION_TARGET_FRAME_INTERVAL_MS)

//! Fills a ring of @p thickness along the edge of the display @p ctx draws for, as round window
//! transitions cover what moves past the edge with.
void window_transition_draw_outer_ring(GContext *ctx, int16_t thickness, GColor ring_color);
