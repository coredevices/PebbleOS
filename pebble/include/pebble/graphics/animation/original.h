/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/animation/original.h
//! The original animation scheduler.
//!
//! Processes that want the toolkit's original behaviour run their animations on another
//! scheduler, which the application provides; it keeps its state in the AnimationState in place
//! of the toolkit's. The toolkit then forwards the animation API to it.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/graphics/animation/animation.h>
#include <pebble/graphics/animation/private.h>
#include <pebble/graphics/animation/property_animation.h>

struct Layer;

typedef struct AnimationOriginalScheduler {
  //! Sets up the scheduler in @p state.
  void (*init)(AnimationState *state);

  Animation *(*create)(void);
  void (*destroy)(Animation *animation);
  void (*schedule)(Animation *animation);
  void (*unschedule)(Animation *animation);
  void (*unschedule_all)(void);
  bool (*is_scheduled)(Animation *animation);
  void (*set_handlers)(Animation *animation, AnimationHandlers handlers, void *context);
  AnimationHandlers (*get_handlers)(Animation *animation);
  void (*set_implementation)(Animation *animation, const AnimationImplementation *implementation);
  const AnimationImplementation *(*get_implementation)(Animation *animation);
  void *(*get_context)(Animation *animation);
  void (*set_delay)(Animation *animation, uint32_t delay_ms);
  uint32_t (*get_delay)(Animation *animation);
  uint32_t (*get_abs_start_time)(Animation *animation);
  void (*set_duration)(Animation *animation, uint32_t duration_ms);
  uint32_t (*get_duration)(Animation *animation);
  void (*set_curve)(Animation *animation, AnimationCurve curve);
  AnimationCurve (*get_curve)(Animation *animation);
  void (*set_custom_curve)(Animation *animation, AnimationCurveFunction function);
  AnimationCurveFunction (*get_custom_curve)(Animation *animation);
  //! The first scheduled animation of @p state, or NULL.
  Animation *(*get_first_scheduled)(AnimationState *state);
  //! The scheduled animation after @p animation, or NULL.
  Animation *(*get_next_scheduled)(Animation *animation);

  PropertyAnimation *(*property_create)(const PropertyAnimationImplementation *implementation,
                                        void *subject, void *from_value, void *to_value);
  void (*property_init)(PropertyAnimation *animation,
                        const PropertyAnimationImplementation *implementation, void *subject,
                        void *from_value, void *to_value);
  PropertyAnimation *(*property_create_layer_frame)(struct Layer *layer, GRect *from_frame,
                                                    GRect *to_frame);
  void (*property_init_layer_frame)(PropertyAnimation *animation, struct Layer *layer,
                                    GRect *from_frame, GRect *to_frame);
  void (*property_destroy)(PropertyAnimation *animation);
  void (*property_update_int16)(PropertyAnimation *animation, uint32_t distance_normalized);
  void (*property_update_gpoint)(PropertyAnimation *animation, uint32_t distance_normalized);
  void (*property_update_grect)(PropertyAnimation *animation, uint32_t distance_normalized);
  //! Where the subject of @p animation is stored.
  void **(*property_subject)(PropertyAnimation *animation);
  //! Where the from value of @p animation is stored.
  void *(*property_from)(PropertyAnimation *animation);
  //! Where the to value of @p animation is stored.
  void *(*property_to)(PropertyAnimation *animation);
} AnimationOriginalScheduler;

//! The original scheduler, or NULL when the application has none.
const AnimationOriginalScheduler *animation_get_original_scheduler(void);
