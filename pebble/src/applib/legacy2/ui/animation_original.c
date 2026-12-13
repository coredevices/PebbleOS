/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/list.h>

#include <pebble/applib/legacy2/ui/animation_legacy2.h>
#include <pebble/applib/legacy2/ui/animation_private_legacy2.h>
#include <pebble/applib/legacy2/ui/property_animation_legacy2.h>
#include <pebble/graphics/animation/original.h>

#ifdef CONFIG_APP_INSTALL

#if !UNITTEST && __SIZEOF_POINTER__ == 4
static_assert(sizeof(AnimationState) <= sizeof(AnimationLegacy2Scheduler),
              "Animation state larger than allowed for 2.0 compatibility");
#endif

#define A(animation)  ((AnimationLegacy2 *)(animation))
#define PA(animation) ((PropertyAnimationLegacy2 *)(animation))

static void prv_init(AnimationState *state) {
  animation_legacy2_private_init_scheduler((AnimationLegacy2Scheduler *)state);
}

static Animation *prv_create(void) {
  return (Animation *)animation_legacy2_create();
}

static void prv_destroy(Animation *animation) {
  animation_legacy2_destroy(A(animation));
}

static void prv_schedule(Animation *animation) {
  animation_legacy2_schedule(A(animation));
}

static void prv_unschedule(Animation *animation) {
  animation_legacy2_unschedule(A(animation));
}

static bool prv_is_scheduled(Animation *animation) {
  return animation_legacy2_is_scheduled(A(animation));
}

static void prv_set_handlers(Animation *animation, AnimationHandlers handlers, void *context) {
  const AnimationLegacy2Handlers legacy = {
    .started = (AnimationLegacy2StartedHandler)handlers.started,
    .stopped = (AnimationLegacy2StoppedHandler)handlers.stopped,
  };
  animation_legacy2_set_handlers(A(animation), legacy, context);
}

static AnimationHandlers prv_get_handlers(Animation *animation) {
  return (AnimationHandlers){
    .started = (AnimationStartedHandler)A(animation)->handlers.started,
    .stopped = (AnimationStoppedHandler)A(animation)->handlers.stopped,
  };
}

static void prv_set_implementation(Animation *animation,
                                   const AnimationImplementation *implementation) {
  animation_legacy2_set_implementation(A(animation),
                                       (const AnimationLegacy2Implementation *)implementation);
}

static const AnimationImplementation *prv_get_implementation(Animation *animation) {
  return (const AnimationImplementation *)A(animation)->implementation;
}

static void *prv_get_context(Animation *animation) {
  return A(animation)->context;
}

static void prv_set_delay(Animation *animation, uint32_t delay_ms) {
  animation_legacy2_set_delay(A(animation), delay_ms);
}

static uint32_t prv_get_delay(Animation *animation) {
  return A(animation)->delay_ms;
}

static uint32_t prv_get_abs_start_time(Animation *animation) {
  return A(animation)->abs_start_time_ms;
}

static void prv_set_duration(Animation *animation, uint32_t duration_ms) {
  animation_legacy2_set_duration(A(animation), duration_ms);
}

static uint32_t prv_get_duration(Animation *animation) {
  return A(animation)->duration_ms;
}

static void prv_set_curve(Animation *animation, AnimationCurve curve) {
  animation_legacy2_set_curve(A(animation), curve);
}

static AnimationCurve prv_get_curve(Animation *animation) {
  return A(animation)->curve;
}

static void prv_set_custom_curve(Animation *animation, AnimationCurveFunction function) {
  animation_legacy2_set_custom_curve(A(animation), function);
}

static AnimationCurveFunction prv_get_custom_curve(Animation *animation) {
  return animation_legacy2_get_custom_curve(A(animation));
}

static Animation *prv_get_first_scheduled(AnimationState *state) {
  return (Animation *)((AnimationLegacy2Scheduler *)state)->head;
}

static Animation *prv_get_next_scheduled(Animation *animation) {
  return (Animation *)list_get_next(&A(animation)->list_node);
}

static PropertyAnimation *prv_property_create(const PropertyAnimationImplementation *implementation,
                                              void *subject, void *from_value, void *to_value) {
  return (PropertyAnimation *)property_animation_legacy2_create(
      (const PropertyAnimationLegacy2Implementation *)implementation, subject, from_value,
      to_value);
}

static void prv_property_init(PropertyAnimation *animation,
                              const PropertyAnimationImplementation *implementation, void *subject,
                              void *from_value, void *to_value) {
  property_animation_legacy2_init(PA(animation),
                                  (const PropertyAnimationLegacy2Implementation *)implementation,
                                  subject, from_value, to_value);
}

static PropertyAnimation *prv_property_create_layer_frame(struct Layer *layer, GRect *from_frame,
                                                          GRect *to_frame) {
  return (PropertyAnimation *)property_animation_legacy2_create_layer_frame(layer, from_frame,
                                                                            to_frame);
}

static void prv_property_init_layer_frame(PropertyAnimation *animation, struct Layer *layer,
                                          GRect *from_frame, GRect *to_frame) {
  property_animation_legacy2_init_layer_frame(PA(animation), layer, from_frame, to_frame);
}

static void prv_property_destroy(PropertyAnimation *animation) {
  property_animation_legacy2_destroy(PA(animation));
}

static void prv_property_update_int16(PropertyAnimation *animation, uint32_t distance_normalized) {
  property_animation_legacy2_update_int16(PA(animation), distance_normalized);
}

static void prv_property_update_gpoint(PropertyAnimation *animation, uint32_t distance_normalized) {
  property_animation_legacy2_update_gpoint(PA(animation), distance_normalized);
}

static void prv_property_update_grect(PropertyAnimation *animation, uint32_t distance_normalized) {
  property_animation_legacy2_update_grect(PA(animation), distance_normalized);
}

static void **prv_property_subject(PropertyAnimation *animation) {
  return &PA(animation)->subject;
}

static void *prv_property_from(PropertyAnimation *animation) {
  return &PA(animation)->values.from;
}

static void *prv_property_to(PropertyAnimation *animation) {
  return &PA(animation)->values.to;
}

static const AnimationOriginalScheduler s_scheduler = {
  .init = prv_init,
  .create = prv_create,
  .destroy = prv_destroy,
  .schedule = prv_schedule,
  .unschedule = prv_unschedule,
  .unschedule_all = animation_legacy2_unschedule_all,
  .is_scheduled = prv_is_scheduled,
  .set_handlers = prv_set_handlers,
  .get_handlers = prv_get_handlers,
  .set_implementation = prv_set_implementation,
  .get_implementation = prv_get_implementation,
  .get_context = prv_get_context,
  .set_delay = prv_set_delay,
  .get_delay = prv_get_delay,
  .get_abs_start_time = prv_get_abs_start_time,
  .set_duration = prv_set_duration,
  .get_duration = prv_get_duration,
  .set_curve = prv_set_curve,
  .get_curve = prv_get_curve,
  .set_custom_curve = prv_set_custom_curve,
  .get_custom_curve = prv_get_custom_curve,
  .get_first_scheduled = prv_get_first_scheduled,
  .get_next_scheduled = prv_get_next_scheduled,
  .property_create = prv_property_create,
  .property_init = prv_property_init,
  .property_create_layer_frame = prv_property_create_layer_frame,
  .property_init_layer_frame = prv_property_init_layer_frame,
  .property_destroy = prv_property_destroy,
  .property_update_int16 = prv_property_update_int16,
  .property_update_gpoint = prv_property_update_gpoint,
  .property_update_grect = prv_property_update_grect,
  .property_subject = prv_property_subject,
  .property_from = prv_property_from,
  .property_to = prv_property_to,
};

const AnimationOriginalScheduler *animation_get_original_scheduler(void) {
  return &s_scheduler;
}

#else

const AnimationOriginalScheduler *animation_get_original_scheduler(void) {
  return nullptr;
}

#endif
