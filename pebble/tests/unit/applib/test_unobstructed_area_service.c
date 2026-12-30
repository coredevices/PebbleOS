/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl_test.h>
#include <pebble/applib/ui/layer.h>
#include <pebble/applib/unobstructed_area_service_private.h>
#include <pebble_asserts.h>

// Stubs
/////////////////////
#include <stubs_app_state.h>

// Fakes
/////////////////////
#include <pbl/wire/wire.h>

#include <pebble/applib/graphics/framebuffer.h>

static struct pbl_wire_subscriber *s_subscriber;
static void *s_last_datum;
static bool s_notified;

void pbl_wire_subscribe(struct pbl_wire_subscriber *subscriber) {
  pbl_test_assert_ptr_eq(s_subscriber, nullptr);
  s_subscriber = subscriber;
}

void pbl_wire_unsubscribe(struct pbl_wire_subscriber *subscriber) {
  if (s_subscriber == subscriber) {
    s_subscriber = nullptr;
  }
}

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  pbl_test_assert_ptr_eq(subscribers, &unobstructed_area_chan);
  s_last_datum = data;
  s_notified = true;
}

static void prv_handle_last(void) {
  pbl_test_assert(s_notified);
  pbl_test_assert(s_subscriber);
  s_subscriber->fn(s_last_datum, s_subscriber->context);
}

// Statics
/////////////////////

void *s_context_target;

typedef struct UnobstructedAreaTestData {
  void *context;
  int num_will_change_calls;
  int num_change_calls;
  int num_did_change_calls;
  GRect last_will_change_final_area;
  AnimationProgress last_change_progress;
} UnobstructedAreaTestData;

UnobstructedAreaTestData s_data;

static void prv_will_change(GRect final_area, void *context) {
  s_data.last_will_change_final_area = final_area;
  pbl_test_assert_ptr_eq(context, s_data.context);
  s_data.num_will_change_calls++;
}

static void prv_change(AnimationProgress progress, void *context) {
  s_data.last_change_progress = progress;
  pbl_test_assert_ptr_eq(context, s_data.context);
  s_data.num_change_calls++;
}

static void prv_did_change(void *context) {
  pbl_test_assert_ptr_eq(context, s_data.context);
  s_data.num_did_change_calls++;
}

// Test boilerplate
/////////////////////

PBL_TEST_SETUP(unobstructed_area_service) {
  s_data = (UnobstructedAreaTestData){
    .context = &s_context_target,
    .last_change_progress = -1,
  };

  s_subscriber = nullptr;
  s_last_datum = nullptr;
  s_notified = false;
  static FrameBuffer s_framebuffer;
  s_framebuffer = (FrameBuffer){.size = DISP_FRAME.size};
  s_app_state_framebuffer = &s_framebuffer;

  unobstructed_area_service_init(app_state_get_unobstructed_area_state(), PBL_DISPLAY_HEIGHT);
}

PBL_TEST_TEARDOWN(unobstructed_area_service) {
  app_unobstructed_area_service_unsubscribe();
  unobstructed_area_service_deinit(app_state_get_unobstructed_area_state());
}

// Tests
//////////////////////

PBL_TEST(unobstructed_area_service, subscribe) {
  // Unsubscribing first should not crash
  app_unobstructed_area_service_unsubscribe();
  pbl_test_assert(
      !unobstructed_area_service_is_subscribed(app_state_get_unobstructed_area_state()));
  pbl_test_assert(
      !unobstructed_area_service_has_requested_area(app_state_get_unobstructed_area_state()));
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.will_change);
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.change);
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.did_change);

  // Subscribing should subscribe to the service's channel
  UnobstructedAreaHandlers handlers = {
    .will_change = prv_will_change,
    .change = prv_change,
    .did_change = prv_did_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.will_change,
                         prv_will_change);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.change, prv_change);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.did_change,
                         prv_did_change);
  pbl_test_assert(unobstructed_area_service_is_subscribed(app_state_get_unobstructed_area_state()));

  // Unsubscribing after subscription should cancel subscriptions
  app_unobstructed_area_service_unsubscribe();
  pbl_test_assert(
      !unobstructed_area_service_is_subscribed(app_state_get_unobstructed_area_state()));
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.will_change);
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.change);
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.did_change);

  // Unsubscribing again should not crash
  app_unobstructed_area_service_unsubscribe();
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.will_change);
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.change);
  pbl_test_assert(!app_state_get_unobstructed_area_state()->handlers.did_change);
}

PBL_TEST(unobstructed_area_service, will_change) {
  UnobstructedAreaHandlers handlers = {
    .will_change = prv_will_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.will_change,
                         prv_will_change);

  const GRect from_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 400);
  const GRect to_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  unobstructed_area_service_will_change(from_area.size.h, to_area.size.h);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_will_change_calls, 1);
  const GRect to_area_expected = GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_MIN(200, PBL_DISPLAY_HEIGHT));
  pbl_test_assert_grect_eq(s_data.last_will_change_final_area, to_area_expected);
}

PBL_TEST(unobstructed_area_service, will_change_twice) {
  UnobstructedAreaHandlers handlers = {
    .will_change = prv_will_change,
    .did_change = prv_did_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.will_change,
                         prv_will_change);

  const GRect from_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 400);
  const GRect to_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  unobstructed_area_service_will_change(from_area.size.h, to_area.size.h);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_will_change_calls, 1);
  pbl_test_assert_eq(s_data.num_did_change_calls, 0);

  unobstructed_area_service_will_change(to_area.size.h, from_area.size.h);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_did_change_calls, 1);
  pbl_test_assert_eq(s_data.num_will_change_calls, 2);
  const GRect from_area_expected = GRect(0, 0, PBL_DISPLAY_WIDTH, PBL_MIN(400, PBL_DISPLAY_HEIGHT));
  pbl_test_assert_grect_eq(s_data.last_will_change_final_area, from_area_expected);

  unobstructed_area_service_did_change(from_area.size.h);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_will_change_calls, 2);
  pbl_test_assert_eq(s_data.num_did_change_calls, 2);
}

PBL_TEST(unobstructed_area_service, change) {
  UnobstructedAreaHandlers handlers = {
    .change = prv_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.change, prv_change);

  const GRect from_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 400);
  const GRect to_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  unobstructed_area_service_will_change(from_area.size.h, to_area.size.h);
  prv_handle_last();

  const GRect area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  const AnimationProgress progress = ANIMATION_NORMALIZED_MAX / 2;
  unobstructed_area_service_change(area.size.h, to_area.size.h, progress);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_change_calls, 1);
  pbl_test_assert_eq(s_data.last_change_progress, progress);
}

PBL_TEST(unobstructed_area_service, change_after_subscribe) {
  const GRect from_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 400);
  const GRect to_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  unobstructed_area_service_will_change(from_area.size.h, to_area.size.h);

  UnobstructedAreaHandlers handlers = {
    .will_change = prv_will_change,
    .change = prv_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.change, prv_change);

  const GRect area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  const AnimationProgress progress = ANIMATION_NORMALIZED_MAX / 2;
  unobstructed_area_service_change(area.size.h, to_area.size.h, progress);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_will_change_calls, 1);
  pbl_test_assert_eq(s_data.num_change_calls, 1);
  pbl_test_assert_eq(s_data.last_change_progress, progress);
}

PBL_TEST(unobstructed_area_service, change_no_will) {
  UnobstructedAreaHandlers handlers = {
    .will_change = prv_will_change,
    .change = prv_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.change, prv_change);

  const GRect to_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  const GRect area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  const AnimationProgress progress = ANIMATION_NORMALIZED_MAX / 2;
  unobstructed_area_service_change(area.size.h, to_area.size.h, progress);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_will_change_calls, 1);
  pbl_test_assert_eq(s_data.num_change_calls, 1);
  pbl_test_assert_eq(s_data.last_change_progress, progress);
}

PBL_TEST(unobstructed_area_service, did_change) {
  UnobstructedAreaHandlers handlers = {
    .did_change = prv_did_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.did_change,
                         prv_did_change);

  const GRect from_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 400);
  const GRect to_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  unobstructed_area_service_will_change(from_area.size.h, to_area.size.h);
  prv_handle_last();

  unobstructed_area_service_did_change(to_area.size.h);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_did_change_calls, 1);
}

PBL_TEST(unobstructed_area_service, did_change_after_subscribe) {
  const GRect from_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 400);
  const GRect to_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  unobstructed_area_service_will_change(from_area.size.h, to_area.size.h);

  UnobstructedAreaHandlers handlers = {
    .will_change = prv_will_change,
    .did_change = prv_did_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.did_change,
                         prv_did_change);

  unobstructed_area_service_did_change(to_area.size.h);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_will_change_calls, 1);
  pbl_test_assert_eq(s_data.num_did_change_calls, 1);
}

PBL_TEST(unobstructed_area_service, did_change_no_will) {
  UnobstructedAreaHandlers handlers = {
    .will_change = prv_will_change,
    .did_change = prv_did_change,
  };
  app_unobstructed_area_service_subscribe(handlers, s_data.context);
  pbl_test_assert(s_subscriber);
  pbl_test_assert_ptr_eq(app_state_get_unobstructed_area_state()->handlers.did_change,
                         prv_did_change);

  const GRect to_area = GRect(0, 0, PBL_DISPLAY_WIDTH, 200);
  unobstructed_area_service_did_change(to_area.size.h);
  prv_handle_last();
  pbl_test_assert_eq(s_data.num_will_change_calls, 1);
  pbl_test_assert_eq(s_data.num_did_change_calls, 1);
}

PBL_TEST(unobstructed_area_service, layer_no_clip) {
  app_state_get_unobstructed_area_state()->area = GRect(0, 0, 400, 400);
  pbl_test_assert(
      !unobstructed_area_service_has_requested_area(app_state_get_unobstructed_area_state()));

  Layer root_layer = {
    .bounds = GRect(100, 100, 200, 200),
  };
  GRect unobstructed_bounds;
  layer_get_unobstructed_bounds(&root_layer, &unobstructed_bounds);
  pbl_test_assert_grect_eq(unobstructed_bounds, root_layer.bounds);
  pbl_test_assert(
      unobstructed_area_service_has_requested_area(app_state_get_unobstructed_area_state()));
}

PBL_TEST(unobstructed_area_service, layer_clip_x_y) {
  app_state_get_unobstructed_area_state()->area = GRect(0, 0, 400, 400);

  Layer root_layer = {
    .bounds = GRect(210, 220, 300, 300),
  };
  GRect unobstructed_bounds;
  layer_get_unobstructed_bounds(&root_layer, &unobstructed_bounds);
  pbl_test_assert_grect_eq(unobstructed_bounds, GRect(210, 220, 190, 180));
}

PBL_TEST(unobstructed_area_service, layer_clip_nx_ny) {
  app_state_get_unobstructed_area_state()->area = GRect(0, 0, 400, 400);

  Layer root_layer = {
    .bounds = GRect(-110, -120, 300, 300),
  };
  GRect unobstructed_bounds;
  layer_get_unobstructed_bounds(&root_layer, &unobstructed_bounds);
  pbl_test_assert_grect_eq(unobstructed_bounds, GRect(0, 0, 190, 180));
}

PBL_TEST(unobstructed_area_service, nested_layer_no_clip) {
  app_state_get_unobstructed_area_state()->area = GRect(0, 0, 400, 400);

  Layer root_layer = {
    .bounds = GRect(30, 30, 30, 30),
  };
  Layer layer = {
    .bounds = GRect(20, 20, 20, 20),
  };
  layer_add_child(&root_layer, &layer);
  GRect unobstructed_bounds;
  layer_get_unobstructed_bounds(&layer, &unobstructed_bounds);
  pbl_test_assert_grect_eq(unobstructed_bounds, layer.bounds);
}

PBL_TEST(unobstructed_area_service, nested_layer_clip_x_y) {
  app_state_get_unobstructed_area_state()->area = GRect(0, 0, 400, 400);
  Layer root_layer = {
    .bounds = GRect(150, 120, 10, 10), // The size of the parent layer has no affect
  };
  Layer layer = {
    .bounds = GRect(110, 130, 300, 200),
  };
  layer_add_child(&root_layer, &layer);
  GRect unobstructed_bounds;
  layer_get_unobstructed_bounds(&layer, &unobstructed_bounds);
  pbl_test_assert_grect_eq(unobstructed_bounds, GRect(110, 130, 140, 150));
}

PBL_TEST(unobstructed_area_service, nested_layer_clip_nx_ny) {
  app_state_get_unobstructed_area_state()->area = GRect(0, 0, 400, 400);
  Layer root_layer = {
    .bounds = GRect(-150, -120, 10, 10), // The size of the parent layer has no affect
  };
  Layer layer = {
    .bounds = GRect(-110, -130, 300, 290),
  };
  layer_add_child(&root_layer, &layer);
  GRect unobstructed_bounds;
  layer_get_unobstructed_bounds(&layer, &unobstructed_bounds);
  pbl_test_assert_grect_eq(unobstructed_bounds, GRect(150, 120, 40, 40));
}
