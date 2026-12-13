/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <applib/applib_malloc.auto.h>
#include <pebble/graphics/animation/animation_timing.h>
#include <pebble/graphics/animation/gdraw_command_transforms.h>
#include <pebble/graphics/ui/kino/kino_reel.h>
#include <pebble/graphics/ui/kino/kino_reel/morph_square.h>
#include <pebble/graphics/ui/kino/kino_reel/transform.h>

typedef struct {
  KinoReel *reel;
} MorphSquareData;

static void prv_destructor(void *context) {
  MorphSquareData *data = context;
  applib_free(data);
}

static void prv_apply_transform(GDrawCommandList *list, const GSize size, const GRect *from,
                                const GRect *to, AnimationProgress normalized, void *context) {
  MorphSquareData *data = context;

  AnimationProgress curved;
  if (!kino_reel_transform_get_to_reel(data->reel)) {
    curved = animation_timing_curve(normalized, AnimationCurveEaseInOut);
  } else if (normalized < ANIMATION_NORMALIZED_MAX / 2) {
    curved = animation_timing_curve(2 * normalized, AnimationCurveEaseInOut);
  } else {
    curved = animation_timing_curve(2 * (ANIMATION_NORMALIZED_MAX - normalized),
                                    AnimationCurveEaseInOut);
  }

  gdraw_command_list_attract_to_square(list, size, curved);
}

static const TransformImpl MORPH_SQUARE_TRANSFORM_IMPL = {
  .destructor = prv_destructor,
  .apply = prv_apply_transform,
};

KinoReel *kino_reel_morph_square_create(KinoReel *from_reel, bool take_ownership) {
  MorphSquareData *data = applib_malloc(sizeof(MorphSquareData));
  if (!data) {
    return nullptr;
  }

  GRect frame = {GPointZero, kino_reel_get_size(from_reel)};

  KinoReel *reel = kino_reel_transform_create(&MORPH_SQUARE_TRANSFORM_IMPL, data);
  if (reel) {
    data->reel = reel;
    kino_reel_transform_set_from_reel(reel, from_reel, take_ownership);
    kino_reel_transform_set_layer_frame(reel, frame);
    kino_reel_transform_set_from_frame(reel, frame);
    kino_reel_transform_set_to_frame(reel, frame);
  } else {
    prv_destructor(data);
  }
  return reel;
}
