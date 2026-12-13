/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/util/math.h>

#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/ui/layer.h>
#include <pebble/applib/unobstructed_area_service_private.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/syscall/syscall.h>

//! Converts a point from screen coordinates to layer coordinates, including the layer's own offset
//! within its parent. A root layer is at the screen origin.
static void prv_screen_point_to_layer(const Layer *layer, GPoint *point) {
  if (layer->parent) {
    gpoint_sub_eq(point, layer_convert_point_to_screen(layer->parent, layer->frame.origin));
  }
}

void layer_get_unobstructed_bounds(const Layer *layer, GRect *bounds_out) {
  PBL_ASSERT_TASK(PebbleTask_App);
  if (!layer || !bounds_out) {
    return;
  }
  GRect area;
  unobstructed_area_service_get_area(app_state_get_unobstructed_area_state(), &area);
  prv_screen_point_to_layer(layer, &area.origin);
  layer_get_bounds(layer, bounds_out);
  grect_clip(bounds_out, &area);
}

//! The inset of the largest upright rectangle of the proportions of a round display that lies
//! within it: half of what 1/sqrt(2) of a side leaves, rounded up so the corners stay inside.
static int16_t prv_round_display_inset(int16_t side) {
  return (side - ((int32_t)side * 181) / 256 + 1) / 2;
}

void layer_get_safe_bounds(const Layer *layer, GRect *bounds_out) {
  PBL_ASSERT_TASK(PebbleTask_App);
  if (!layer || !bounds_out) {
    return;
  }
  layer_get_unobstructed_bounds(layer, bounds_out);
  const FrameBuffer *fb = app_state_get_framebuffer();
  if (!PBL_IF_ROUND_ELSE(true, false) || !fb) {
    return;
  }
  // A round display cuts the corners of what is drawn to it
  GRect area = grect_inset(
      (GRect){.size = fb->size},
      GEdgeInsets(prv_round_display_inset(fb->size.h), prv_round_display_inset(fb->size.w)));
  prv_screen_point_to_layer(layer, &area.origin);
  grect_clip(bounds_out, &area);
}

GRect layer_get_safe_bounds_by_value(const Layer *layer) {
  GRect bounds = GRectZero;
  layer_get_safe_bounds(layer, &bounds);
  return bounds;
}

bool layer_get_mic_accessory_bounds(const Layer *layer, GRect *bounds_out) {
  PBL_ASSERT_TASK(PebbleTask_App);
  if (!bounds_out) {
    return false;
  }
  *bounds_out = GRectZero;
  GRect area;
  if (!layer || !sys_mic_banner_get_accessory_area(&area)) {
    return false;
  }
  prv_screen_point_to_layer(layer, &area.origin);
  // Clip only the sides: the area keeps the bar's height as it slides, so what is laid out in it
  // moves with the indicator instead of squashing
  GRect bounds;
  layer_get_bounds(layer, &bounds);
  const int16_t left = PBL_MAX(area.origin.x, bounds.origin.x);
  const int16_t right = PBL_MIN(grect_get_max_x(&area), grect_get_max_x(&bounds));
  if (right <= left) {
    return false;
  }
  area.origin.x = left;
  area.size.w = right - left;
  *bounds_out = area;
  return true;
}

GRect layer_get_unobstructed_bounds_by_value(const Layer *layer) {
  GRect bounds;
  layer_get_unobstructed_bounds(layer, &bounds);
  return bounds;
}
