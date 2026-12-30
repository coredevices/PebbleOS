/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/graphics/animation/animation.h>
#include <pebble/graphics/draw/gcontext.h>
#include <pebble/services/compositor/compositor_transitions.h>
#include <pebble/services/compositor/default/compositor_dot_transitions.h>
#include <pebble/services/compositor/default/compositor_port_hole_transitions.h>

// Fakes
///////////////////////////////////////////////////////////

static GContext s_ctx;

//! Order in which the app framebuffer, the modals and the ring were drawn
static int s_draw_seq;
static int s_app_copy_seq;
static GRect s_app_copy_rect;
static int s_modal_seq;
static int s_modal_count;
static GPoint s_modal_origin;
static int s_ring_seq;

void compositor_scaled_app_fb_copy(const GRect update_rect, bool copy_relative_to_origin) {
  s_app_copy_seq = ++s_draw_seq;
  s_app_copy_rect = update_rect;
}

void compositor_render_modal(void) {
  s_modal_seq = ++s_draw_seq;
  ++s_modal_count;
  s_modal_origin = s_ctx.draw_state.drawing_box.origin;
}

void window_transition_draw_outer_ring(GContext *ctx, int16_t thickness, GColor ring_color) {
  s_ring_seq = ++s_draw_seq;
}

void graphics_fill_radial_internal(GContext *ctx, GPoint center, uint16_t radius_inner,
                                   uint16_t radius_outer, int32_t angle_start, int32_t angle_end) {
  s_ring_seq = ++s_draw_seq;
}

void graphics_private_move_pixels_horizontally(GBitmap *bitmap, int16_t delta_x,
                                               bool patch_garbage) {
}

void graphics_private_move_pixels_vertically(GBitmap *bitmap, int16_t delta_y) {
}

bool compositor_transition_app_to_app_should_be_skipped(void) {
  return false;
}

static void *s_animation_context;
bool animation_set_handlers(Animation *animation, AnimationHandlers handlers, void *context) {
  s_animation_context = context;
  return true;
}

void *animation_get_context(Animation *animation) {
  return s_animation_context;
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(compositor_round_transitions) {
  s_ctx = (GContext){
    .draw_state.clip_box = {{0, 0}, {PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT}},
    .draw_state.drawing_box = {{0, 0}, {PBL_DISPLAY_WIDTH, PBL_DISPLAY_HEIGHT}},
  };
  s_draw_seq = 0;
  s_app_copy_seq = 0;
  s_app_copy_rect = GRectZero;
  s_modal_seq = 0;
  s_modal_count = 0;
  s_modal_origin = GPointZero;
  s_ring_seq = 0;
  s_animation_context = nullptr;
}

PBL_TEST_TEARDOWN(compositor_round_transitions) {
}

//! The outgoing frame of a port hole transition already holds its modals
PBL_TEST(compositor_round_transitions, port_hole_skips_modals_in_first_half) {
  const CompositorTransition *transition =
      compositor_port_hole_transition_app_get(CompositorTransitionDirectionLeft);
  pbl_test_assert(transition->skip_modal_render_after_update);

  transition->init(nullptr);
  transition->update(&s_ctx, nullptr, ANIMATION_NORMALIZED_MAX / 4);
  pbl_test_assert_eq(s_modal_count, 0);
}

//! A transparent modal such as the timeline peek must arrive with the incoming app, under the ring
PBL_TEST(compositor_round_transitions, port_hole_moves_modals_with_app) {
  static const CompositorTransitionDirection directions[] = {
    CompositorTransitionDirectionLeft,
    CompositorTransitionDirectionRight,
    CompositorTransitionDirectionUp,
    CompositorTransitionDirectionDown,
  };
  for (unsigned i = 0; i < PBL_ARRAY_SIZE(directions); i++) {
    const CompositorTransition *transition = compositor_port_hole_transition_app_get(directions[i]);
    transition->init(nullptr);
    s_modal_count = 0;
    transition->update(&s_ctx, nullptr, (ANIMATION_NORMALIZED_MAX * 3) / 4);

    pbl_test_assert_eq(s_modal_count, 1);
    pbl_test_assert(!gpoint_equal(&s_app_copy_rect.origin, &GPointZero));
    pbl_test_assert(gpoint_equal(&s_modal_origin, &s_app_copy_rect.origin));
    pbl_test_assert(s_app_copy_seq < s_modal_seq);
    pbl_test_assert(s_modal_seq < s_ring_seq);
    // The drawing box is restored for whatever draws next
    pbl_test_assert(gpoint_equal(&s_ctx.draw_state.drawing_box.origin, &GPointZero));
  }
}

//! Expanding from the timeline dot reveals the watchface together with its peek, under the ring
PBL_TEST(compositor_round_transitions, dot_expanding_draws_modals_under_ring) {
  const CompositorTransition *transition = compositor_dot_transition_timeline_get(
      true /* timeline_is_future */, false /* timeline_is_destination */);
  pbl_test_assert(transition->skip_modal_render_after_update);

  transition->init(nullptr);
  transition->update(&s_ctx, nullptr, ANIMATION_NORMALIZED_MAX / 2);

  pbl_test_assert_eq(s_modal_count, 1);
  pbl_test_assert(s_app_copy_seq < s_modal_seq);
  pbl_test_assert(s_modal_seq < s_ring_seq);
}

//! Collapsing into the timeline dot shrinks the outgoing frame, which already holds its modals
PBL_TEST(compositor_round_transitions, dot_collapsing_skips_modals) {
  const CompositorTransition *transition = compositor_dot_transition_timeline_get(
      true /* timeline_is_future */, true /* timeline_is_destination */);
  pbl_test_assert(transition->skip_modal_render_after_update);

  transition->init(nullptr);
  transition->update(&s_ctx, nullptr, ANIMATION_NORMALIZED_MAX / 2);

  pbl_test_assert_eq(s_modal_count, 0);
}
