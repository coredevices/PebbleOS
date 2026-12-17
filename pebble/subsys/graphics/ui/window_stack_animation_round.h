/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/ui/window_stack_animation.h>

typedef enum {
  WindowTransitionDirectionUp,
  WindowTransitionDirectionDown,
  WindowTransitionDirectionLeft,
  WindowTransitionDirectionRight,
  WindowTransitionDirectionNone,
} WindowTransitionDirection;

typedef struct {
  WindowTransitionImplementation implementation;
  WindowTransitionDirection transition_direction;
} WindowTransitionRoundImplementation;

extern const WindowTransitionRoundImplementation
    g_window_transition_default_push_implementation_round;
extern const WindowTransitionRoundImplementation
    g_window_transition_default_pop_implementation_round;
